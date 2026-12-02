"""Haven Sound: the sea map (L_HavenSound). The island town of the first sandbox (References/Remake/town.png: a village
on an island of cliffs, its castle on the plaza, cottages with paddocks, fenced plots, a pond, the dock under the
cliff) brought back, bigger, and twice: one for each side, each laid out by hand on its own. Pure numpy (+ scipy for
the route check, when it is there); writes SourceArt/havensound.json and SourceArt/havensound_terrain.npz.

    Blender -b --factory-startup --python Tools/blender/havensound_layout.py          (or: import havensound_layout as R; R.build())
    Tools/.venv/Scripts/python Tools/blender/havensound_layout.py [--debug] [--check]   (--debug: Saved/havensound_plan.png,
                                                                                      the plan from above; --check: the routes)

Written from sunderedisles_layout.py (the same conventions: world metres, +X east, +Y north, +Z up). Seeded.

  the two home islands   the player's in the west, the enemy's in the east, some 235 x 200 m each (the old town's was
                110 m), on rock cliffs 6 m over the sea. Each is a starter village: the castle on its plaza, cottages
                with gardens, two farmsteads, fenced plots, a pond, a watch tower over the harbour, TWO gold mines (one
                the side's own from the start, one a free vein to claim) and groves round the rim. ONE harbour (a
                stone quay under the cliff, the harbour house, the crane, the pier and the side's troop ship; a road
                comes down to it in a dell) and ONE other landing: a cove where the land comes down to a beach.
                Everywhere else the coast is cliff: no ship lands there.
                The two are NOT each other's mirror: different coasts, different villages. What is the same: their
                size, what stands on them, and how far each harbour is from the middle isle.
  three mine isles   the middle isle (between the two harbours), the north isle (nearer the west island) and the south
                isle (nearer the east one): low (2.5 m over the sea: the game's shore maker lays a beach all round
                them, a ship lands anywhere), one neutral gold mine in a crag on each
  the sea       everything else, 896 m of it from edge to edge of the ground's grid: 140 m and more of open water
                between any two lands, rocky islets off the lanes. No way between the five lands but by ship.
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
WAT = -6.0                        # the sea
SEA = WAT
SEABED = -8.0
PLAT = 0.0                        # the villages' ground: 6 m over the sea
COVE_Z = SEA + 2.5                # the coves' strand: low enough for the shore maker to lay its beach (UVLShore::LowRim)
ISLE_Z = SEA + 2.5                # the three mine isles
DOCK_Z = SEA + 1.0                # the quays and piers
FOOT_Z = SEA + 2.0                # the lowest ledge of a sea cliff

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


# ---------------------------------------------------------------------------------------------------- the plan
C0 = (-292.0, -60.0)              # the west island's middle (the player's)
C1 = (292.0, 60.0)                # the east island's (the enemy's)


def w(u, v, *rest):
    """The west island's own metres (from its middle) -> the world."""
    return (C0[0] + u, C0[1] + v) + tuple(rest)


def e(u, v, *rest):
    return (C1[0] + u, C1[1] + v) + tuple(rest)


# ---- the coasts, each drawn on its own, from one end of its harbour's straight shore round the island to the other
# (counter-clockwise). The west island lies broad, its harbour in the middle of its east coast and its cove in the
# north; the east island stands tall, its harbour low on its west coast and its cove in the south-east.
_CW = [(96, 34), (106, 50), (104, 72), (88, 90), (62, 100), (34, 98), (10, 104), (-8, 97), (-20, 80), (-30, 68), (-42, 64), (-54, 68), (-64, 82), (-74, 92),
       (-90, 96), (-110, 84), (-120, 58), (-114, 30), (-122, 2), (-116, -28), (-104, -56), (-88, -80), (-62, -94), (-32, -90),
       (-6, -100), (22, -96), (48, -102), (74, -90), (96, -70), (104, -50), (96, -34)]
_CE = [(-88, -70), (-94, -88), (-80, -108), (-54, -116), (-28, -113), (-4, -119), (22, -116), (34, -100), (42, -88), (53, -84), (66, -88),
       (76, -100), (86, -106), (98, -86), (104, -52), (96, -20), (102, 12), (94, 44), (100, 76), (86, 102), (58, 112), (30, 108), (4, 116),
       (-24, 110), (-50, 114), (-76, 104), (-92, 78), (-86, 48), (-96, 22), (-88, -2)]
COAST0 = _curve([w(*p) for p in _CW])
COAST1 = _curve([e(*p) for p in _CE])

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


def _port(team, origin, yaw, flip):
    """A harbour. origin: the middle point of the straight shore the quay lies against; yaw: the pier's turn (0: it
    runs out south, 90: east, -90: west); flip: -1 lays the harbour house on the other side of the pier. In the
    harbour's own frame a runs along the quay and b out to sea (Sundered Isles' harbour, as it is)."""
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


PORTS = [_port(0, w(96.0, 0.0), 90.0, 1.0), _port(1, e(-88.0, -36.0), -90.0, -1.0)]
SHIP = "SM_TroopShip"

# ---- the roads down: (name, from (x, y, z), to (x, y, z), half width, surface, how steep the ground beside it may
# be). SMOOTH, as Sundered Isles' and Realm v3's ramps: a sloping sheet over the voxels' shelves (SM_HavenSoundRamps).
# Each harbour's road comes down a dell in two easy legs (1 in 14); each cove's path in one (1 in 10).
ROAD_HW = 3.5
_F0, _F1 = PORTS[0]["foot"], PORTS[1]["foot"]
RAMPS = [
    ("port0a", w(30.0, 12.0, PLAT), w(63.0, 1.0, -2.4), ROAD_HW, COBBLE, 0.5),
    ("port0b", w(63.0, 1.0, -2.4), _F0 + (DOCK_Z,), ROAD_HW, COBBLE, 0.5),
    ("cove0", w(-28.0, 30.0, PLAT), w(-39.0, 57.0, COVE_Z), 2.6, DIRT, 0.4),
    ("port1a", e(-30.0, -18.0, PLAT), e(-59.0, -33.0, -2.4), ROAD_HW, COBBLE, 0.5),
    ("port1b", e(-59.0, -33.0, -2.4), _F1 + (DOCK_Z,), ROAD_HW, COBBLE, 0.5),
    ("cove1", e(31.0, -50.0, PLAT), e(49.0, -76.0, COVE_Z), 2.6, DIRT, 0.4),
]
# the coves: (x, y, the strand's radius, how far the dell reaches up to the village's ground)
COVES = [w(-41.0, 63.0, 14.0, 24.0), e(53.0, -81.0, 14.0, 24.0)]
# the ponds: (x, y, radius)
PONDS = [w(-46.0, 6.0, 7.0), e(40.0, 6.0, 8.0)]
POND_DEEP = 0.75                  # the bed lies this far under the bank (nobody wades in: a step is half a metre)

# ---- buildings: name -> (mesh, x, y, z, yaw, team). Fronts face -Y (south) at yaw 0, -X (west) at yaw -90, +X at yaw 90.
KIND = {"SM_Dock": "Dock", "SM_Castle": "Castle", "SM_MineCliff": "Gold Mine", "SM_WatchTower": "Watch Tower", "SM_PlazaBanner": "Village Banner",
        "SM_Farmstead_A": "Farm", "SM_Farmstead_B": "Farm", "SM_Farmstead_C": "Farm"}
BUILD = dict(
    # the west island (the player's)
    castle0=("SM_Castle",) + w(-8.0, 24.0) + (PLAT, 0.0, 0),
    mine0=("SM_MineCliff",) + w(-84.0, 34.0) + (PLAT, 90.0, 0),                 # the side's own, in the north-west crag, its mouth to the village
    vein0=("SM_MineCliff",) + w(62.0, -62.0) + (PLAT, -90.0, "Neutral"),        # the free vein, in the south-east crag
    tower0=("SM_WatchTower",) + w(86.0, 45.0) + (PLAT, 0.0, 0),                 # over the harbour
    farm0a=("SM_Farmstead_A",) + w(58.0, 63.0) + (PLAT, 0.0, 0),
    farm0b=("SM_Farmstead_B",) + w(-56.0, -40.0) + (PLAT, 0.0, 0),
    # the east island (the enemy's)
    castle1=("SM_Castle",) + e(14.0, 52.0) + (PLAT, 0.0, 1),
    mine1=("SM_MineCliff",) + e(58.0, 80.0) + (PLAT, 0.0, 1),                   # the side's own, in the north-east crag
    vein1=("SM_MineCliff",) + e(-52.0, 62.0) + (PLAT, 90.0, "Neutral"),         # the free vein, in the west crag
    tower1=("SM_WatchTower",) + e(-58.0, -86.0) + (PLAT, 90.0, 1),              # on the headland south of the harbour
    farm1a=("SM_Farmstead_A",) + e(62.0, -30.0) + (PLAT, 0.0, 1),
    farm1b=("SM_Farmstead_C",) + e(-28.0, 88.0) + (PLAT, 0.0, 1),
    # the three isles' mines
    mine_mid=("SM_MineCliff", -4.0, 10.0, ISLE_Z, 0.0, "Neutral"),
    mine_north=("SM_MineCliff", -60.0, 292.0, ISLE_Z, 90.0, "Neutral"),
    mine_south=("SM_MineCliff", 64.0, -292.0, ISLE_Z, -90.0, "Neutral"),
)
NEUTRAL_MINES = tuple(k for k in BUILD if BUILD[k][5] == "Neutral")
HOME_MINES = ("mine0", "mine1")
MINES = tuple(k for k in BUILD if BUILD[k][0] == "SM_MineCliff")
FARMS = tuple(k for k in BUILD if k.startswith("farm"))
# the mines' crags (radius, seed) behind each mine, and their hills (crest, reach, seed)
TOR_R = dict(mine0=(13.0, 5), vein0=(11.0, 2), mine1=(13.0, 7), vein1=(11.0, 4), mine_mid=(11.0, 9), mine_north=(10.0, 1), mine_south=(10.0, 6))
HILLS = dict(mine0=(6.0, (5.0, 8.0), 5), vein0=(5.0, (4.0, 7.0), 2), mine1=(6.0, (5.0, 8.0), 7), vein1=(5.0, (4.0, 7.0), 4),
             mine_mid=(5.0, (4.0, 7.0), 9), mine_north=(5.0, (4.0, 7.0), 1), mine_south=(5.0, (4.0, 7.0), 6))
# rocks that stand for the look alone: (x, y, radius, height, seed)
CRAGS = [(-30.0, -10.0, 6.0, 3.0, 21), (-46.0, 310.0, 5.0, 2.5, 22), (50.0, -266.0, 5.0, 3.0, 23), w(-98.0, -22.0, 6.0, 3.0, 24), e(84.0, 30.0, 5.5, 3.0, 25)]

# ---- the houses of the villages (scenery: cottages nobody trains in), each with its garden: (mesh, x, y, yaw)
COTTAGES = [("SM_FarmCottage_A",) + w(12.0, 22.0) + (0.0,), ("SM_FarmCottage_B",) + w(-28.0, -8.0) + (90.0,), ("SM_FarmCottage_B",) + w(-44.0, 22.0) + (90.0,),
            ("SM_FarmCottage_B",) + e(-10.0, 34.0) + (90.0,), ("SM_FarmCottage_A",) + e(40.0, 36.0) + (-90.0,), ("SM_FarmCottage_A",) + e(8.0, 0.0) + (0.0,),
            ("SM_FarmCottage_B",) + e(-28.0, 4.0) + (0.0,)]
# the windmills (the old town's own, SM_Windmill and its turning sails; scenery): (x, y, yaw), door and sails to the front
MILLS = [w(24.0, 53.0) + (0.0,), e(-4.0, -44.0) + (0.0,)]
# the plazas' wells (SM_Well) and a hay cart by each island's plots: (x, y, yaw)
WELLS = [w(-17.5, -3.0) + (20.0,), e(1.5, 29.0) + (-15.0,)]
CARTS = [w(25.0, -46.5) + (12.0,), e(-34.0, 36.5) + (100.0,)]
# orchards: small trees in rows behind a fence (x0, y0, x1, y1, the gate's side)
ORCHARDS = [w(32.0, -19.0) + w(46.0, -7.0) + ("w",), e(-31.0, -66.0) + e(-15.0, -54.0) + ("n",)]
# fenced plots: (x0, y0, x1, y1, what, the gate's side)
PLOTS = [w(-3.0, -39.0) + w(7.0, -30.0) + ("wheat", "n"), w(10.0, -39.0) + w(20.0, -30.0) + ("greens", "n"),
         w(-3.0, -51.0) + w(7.0, -42.0) + ("sheep", "s"), w(10.0, -51.0) + w(20.0, -42.0) + ("wheat", "s"),
         w(15.5, 26.0) + w(23.5, 33.0) + ("greens", "s"), w(-25.0, -19.0) + w(-17.0, -12.0) + ("sheep", "e"), w(-61.0, 15.0) + w(-53.0, 23.0) + ("wheat", "e"),
         e(-62.0, 12.0) + e(-52.0, 21.0) + ("wheat", "e"), e(-62.0, 24.0) + e(-52.0, 33.0) + ("sheep", "e"),
         e(-48.0, 12.0) + e(-38.0, 21.0) + ("greens", "w"), e(-48.0, 24.0) + e(-38.0, 33.0) + ("wheat", "w"),
         e(70.0, -4.0) + e(81.0, 6.0) + ("wheat", "w"), e(70.0, 9.0) + e(81.0, 19.0) + ("greens", "w"),
         e(-19.0, 40.0) + e(-13.0, 47.0) + ("greens", "e"), e(43.0, 28.0) + e(50.0, 35.0) + ("sheep", "s"), e(12.0, -4.0) + e(19.0, 3.0) + ("wheat", "n")]


def _bounds(mesh):
    return meta(mesh).get("bounds", [[-5, -5, 0], [5, 5, 5]])


def _front(mesh, x, y, yaw, out=0.0, along=0.0):
    dx, dy = rot(along, _bounds(mesh)[0][1] - out, yaw)
    return (round(x + dx, 3), round(y + dy, 3))


def _foot(mesh, x, y, yaw, pad=0.0):
    (x0, y0, _), (x1, y1, _) = _bounds(mesh)
    cs = [rot(a, b, yaw) for a in (x0, x1) for b in (y0, y1)]
    return (x + min(c[0] for c in cs) - pad, y + min(c[1] for c in cs) - pad, x + max(c[0] for c in cs) + pad, y + max(c[1] for c in cs) + pad)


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


GATE = {}
for _k in BUILD:
    GATE[_k] = front(_k, 1.5 if BUILD[_k][0] == "SM_MineCliff" else (0.2 if _k.startswith("castle") else (1.2 if _k.startswith("farm") else 0.3)))
G_ = GATE

PLAZA0 = w(-8.0, 4.0)
PLAZA1 = e(14.0, 30.0)
PLAZA_R = 6.2
SPAWN = w(-8.0, 9.0, 0.0)           # x, y, facing (degrees from +X): in front of the player's castle, facing the harbour and the sound
START1 = e(14.0, 35.0, 180.0)
PLAYER_START = SPAWN
RALLY0 = w(22.0, 2.0)               # where each side's troops gather: by the head of the road down to its harbour
RALLY1 = e(-20.0, -6.0)
ZONES = dict(HarbourW=PORTS[0]["middle"], HarbourE=PORTS[1]["middle"], CoveW=COVES[0][:2], CoveE=COVES[1][:2],
             IsleMid=(0.0, -22.0), IsleNorth=(-82.0, 276.0), IsleSouth=(84.0, -274.0))
LANDMASS = [PLAZA0, PLAZA1, (6.0, -24.0), (-84.0, 274.0), (86.0, -272.0)]
PADS = [("mid", 10.0, -22.0, 30.0, 14.0), ("north", -86.0, 276.0, 20.0, 12.0), ("south", 88.0, -272.0, 18.0, 12.0)]


def _roads():
    """The ways: (points, half width, surface). Cobbles in the villages (plaza, castle, the street to the road down,
    the lanes to the cottages); earth tracks to the mines, the farms, the tower and the cove; a track on every isle."""
    out = []
    # ---- the west island
    P = PLAZA0
    street = [P, w(10.0, 11.0), w(22.0, 13.0), w(30.0, 12.0)]
    south = w(-7.0, -25.5)
    out += [
        ([G_["castle0"], P], 2.0, COBBLE),
        (street, 2.2, COBBLE),
        ([P, w(-22.0, 13.0), w(-27.0, 22.0), w(-28.0, 30.0)], 1.5, COBBLE),                                  # round the castle to the cove's path
        ([w(-27.0, 22.0), w(-50.0, 30.0), w(-64.0, 35.0), G_["mine0"]], 1.4, DIRT),                             # to the side's mine
        ([P, w(-8.0, -10.0), south], 1.6, COBBLE),                                                           # south, to the plots
        ([south, w(8.5, -26.5), w(26.0, -27.0), w(40.0, -40.0), w(49.0, -56.0), G_["vein0"]], 1.3, DIRT),      # along the plots to the free vein
        ([south, w(-18.0, -44.0), w(-30.0, -56.0), w(-46.0, -57.0), G_["farm0b"]], 1.2, DIRT),
        ([w(-8.0, -10.0), w(-20.0, -8.0)], 1.1, COBBLE),                                                     # the west cottage's door
        ([w(22.0, 13.0), w(38.0, 30.0), w(48.0, 44.0), G_["farm0a"]], 1.2, DIRT),
        ([w(48.0, 44.0), w(66.0, 40.0), w(78.0, 35.0), G_["tower0"]], 1.1, DIRT),
        ([w(12.0, 12.0), w(12.0, 18.5)], 1.0, COBBLE),                                                       # the street cottage's door
        ([w(38.0, 30.0), w(30.0, 39.0), w(24.0, 48.0)], 1.0, DIRT),                                          # to the mill
    ]
    # ---- the east island
    Q = PLAZA1
    knee = e(-6.0, 8.0)
    head = e(-30.0, -18.0)
    out += [
        ([G_["castle1"], Q], 2.0, COBBLE),
        ([Q, e(4.0, 19.0), knee, e(-18.0, -6.0), head], 2.2, COBBLE),                                         # the street down to the harbour's road
        ([Q, e(30.0, 40.0), e(44.0, 56.0), e(54.0, 66.0), G_["mine1"]], 1.4, DIRT),                             # to the side's mine
        ([Q, e(0.0, 40.0), e(-16.0, 52.0), e(-32.0, 60.0), G_["vein1"]], 1.3, DIRT),                            # to the free vein
        ([e(-16.0, 52.0), e(-24.0, 66.0), G_["farm1b"]], 1.2, DIRT),
        ([knee, e(14.0, -14.0), e(26.0, -36.0), e(31.0, -50.0)], 1.5, DIRT),                                   # to the cove's path
        ([e(26.0, -36.0), e(40.0, -47.0), e(52.0, -46.0), G_["farm1a"]], 1.2, DIRT),
        ([head, e(-38.0, -44.0), e(-44.0, -70.0), e(-48.0, -84.0), G_["tower1"]], 1.1, DIRT),
        ([knee, e(-22.0, 16.0), e(-36.0, 22.5)], 1.2, DIRT),                                                   # the lane between the west plots
        ([e(-36.0, 22.5), e(-50.0, 22.5)], 1.0, DIRT),
        ([Q, e(30.0, 24.0), e(52.0, 12.0), e(66.0, 7.5)], 1.2, DIRT),                                          # round the pond to the east plots
        ([e(4.0, 19.0), e(8.0, 8.0), e(8.0, -3.0)], 1.0, COBBLE),
        ([e(14.0, -14.0), e(6.0, -30.0), e(1.5, -45.0)], 1.0, DIRT),                                          # to the mill
    ]
    # ---- the isles: from the strand to the mine
    out += [
        ([(8.0, -40.0), (4.0, -22.0), (-2.0, -6.0), G_["mine_mid"]], 1.2, DIRT),
        ([(-2.0, -6.0), (16.0, -10.0), (24.0, -14.0)], 1.0, DIRT),                                             # to the old shrine
        ([(-90.0, 262.0), (-76.0, 276.0), (-52.0, 284.0), G_["mine_north"]], 1.2, DIRT),
        ([(94.0, -262.0), (80.0, -272.0), (58.0, -282.0), G_["mine_south"]], 1.2, DIRT),
    ]
    return out


PATHS = _roads()
APRONS = [G_[k] for k in G_]
PLAZAS = [PLAZA0, PLAZA1]
SHRINE = (24.0, -15.0)              # the middle isle's ruin

TREE_CLEAR = {"A": 3.6, "B": 3.4, "C": 2.2, "D": 1.3}
BUILD_MARGIN = 1.5
# the villages' woods, set by hand: (x, y, radius, how many, kinds)
GROVES = [
    w(-98.0, 60.0, 16.0, 9, "CDDCD"), w(16.0, 84.0, 15.0, 9, "CDDDC"), w(88.0, 72.0, 11.0, 5, "DDC"), w(-92.0, -58.0, 16.0, 10, "CDDCB"),
    w(-30.0, -76.0, 13.0, 8, "DDCD"), w(84.0, -72.0, 8.0, 3, "DD"), w(-106.0, 0.0, 9.0, 5, "DCD"), w(-72.0, 76.0, 8.0, 4, "DD"),
    w(30.0, -80.0, 12.0, 6, "DCD"), w(-64.0, 6.0, 8.0, 4, "CDD"), w(40.0, 80.0, 9.0, 4, "DDC"), w(-74.0, -16.0, 9.0, 4, "DCD"),
    e(22.0, 102.0, 13.0, 8, "CDDCD"), e(84.0, 62.0, 12.0, 7, "DDCD"), e(-70.0, 92.0, 12.0, 7, "CDDB"), e(-10.0, -100.0, 14.0, 9, "CDDCD"),
    e(86.0, -14.0, 9.0, 5, "DDC"), e(-76.0, 34.0, 8.0, 4, "DD"), e(84.0, -70.0, 9.0, 4, "DDC"), e(18.0, -78.0, 10.0, 5, "DCD"),
    e(-18.0, 108.0, 9.0, 4, "DDC"), e(64.0, 30.0, 7.0, 3, "CD"), e(-70.0, -4.0, 7.0, 3, "DD"), e(0.0, 72.0, 7.0, 3, "DC"),
    w(4.0, 68.0, 8.0, 4, "DCD"), w(-80.0, -36.0, 7.0, 3, "DD"), w(60.0, -28.0, 7.0, 3, "DC"), w(-10.0, -66.0, 7.0, 3, "DD"),
    e(52.0, -12.0, 7.0, 3, "DC"), e(-62.0, -44.0, 7.0, 3, "DD"), e(24.0, -92.0, 8.0, 4, "DCD"), e(-50.0, -20.0, 6.0, 3, "DD"), e(70.0, 44.0, 6.0, 3, "DD"),
    (32.0, 22.0, 12.0, 6, "DCD"), (-38.0, 14.0, 9.0, 4, "DD"), (-96.0, 300.0, 11.0, 5, "DCD"), (-40.0, 268.0, 8.0, 3, "DD"),
    (92.0, -300.0, 10.0, 5, "DDC"), (56.0, -316.0, 8.0, 3, "DD"),
]
# single trees set by hand in the villages (x, y, kind)
TREES = [w(-58.0, 14.0, "C"), w(-36.0, -2.0, "D"), w(2.0, -12.0, "C"), w(26.0, 2.0, "D"), w(-18.0, 44.0, "D"), w(40.0, 22.0, "C"),
         w(-34.0, -30.0, "D"), w(30.0, -22.0, "D"), w(70.0, 22.0, "D"), w(-4.0, 48.0, "D"),
         e(52.0, -2.0, "C"), e(30.0, 14.0, "D"), e(-6.0, 20.0, "C"), e(26.0, 60.0, "D"), e(-34.0, -4.0, "D"), e(2.0, -30.0, "D"),
         e(-14.0, 72.0, "D"), e(66.0, 50.0, "D"), e(44.0, -22.0, "C"), e(-52.0, 40.0, "D")]
# where a side's first buildings go: no tree set by chance there
YARDS = [PLAZA0 + (30.0,), PLAZA1 + (30.0,)]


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


def ramp_fields(x, y, h, rock):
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
    for (_name, a, b, hw, sf, k) in RAMPS:
        if not (in_box(a, x, y) and in_box(b, x, y)):
            continue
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


def path_fields(x, y):
    """For every cell: the surface of the way it lies on (-1: none), and how far it is from the nearest way's edge."""
    surf = np.full(x.shape, -1, np.int8)
    best = np.full(x.shape, 1e9, np.float32)
    rag = (noise2(x, y, 2.2, 5) - 0.5) * 0.7
    x0, x1, y0, y1 = float(x.min()), float(x.max()), float(y.min()), float(y.max())
    for pts, wd, sf in PATHS:
        if not all(x0 <= p[0] <= x1 and y0 <= p[1] <= y1 for p in pts):
            continue
        cv = _curve(pts, 5) if len(pts) > 2 else pts
        for a, b in zip(cv[:-1], cv[1:]):
            m = (x > min(a[0], b[0]) - wd - 9.0) & (x < max(a[0], b[0]) + wd + 9.0) & (y > min(a[1], b[1]) - wd - 9.0) & (y < max(a[1], b[1]) + wd + 9.0)
            if not m.any():
                continue
            ii, jj = np.nonzero(m)
            sl = (slice(ii.min(), ii.max() + 1), slice(jj.min(), jj.max() + 1))
            d, _t = seg_dist(x[sl], y[sl], a, b)
            take = ((d + rag[sl]) < wd) & (d - wd < best[sl])
            surf[sl] = np.where(take, sf, surf[sl])
            best[sl] = np.minimum(best[sl], d - wd)
    for p in PLAZAS:
        if not in_box(p, x, y):
            continue
        d = np.hypot(x - p[0], y - p[1])
        plaza = (d + rag) < PLAZA_R
        surf = np.where(plaza, COBBLE, surf)
        best = np.minimum(best, d - PLAZA_R)
    return surf, best


def shape(kind, coast, x, y, seed):
    """One land's ground on its own cells (x, y): a home island (kind 'home': cliffs, the village's ground, its
    harbour, cove, pond, roads) or a mine isle ('isle': low and level). -> a dict of its heights, surfaces and masks."""
    n1, n2 = noise2(x, y, 14.0, 3), noise2(x, y, 7.0, 17)
    hs = shash(x, y, 0.5, 13)
    none = np.zeros(x.shape, bool)
    ports = [pt for pt in PORTS if in_box(pt["origin"], x, y)]
    coves = [c for c in COVES if in_box(c, x, y)]
    ponds = [p for p in PONDS if in_box(p, x, y)]
    keys = [k for k in BUILD if in_box(BUILD[k][1:3], x, y)]
    ramps = [r for r in RAMPS if in_box(r[1], x, y)]

    # ---- the coast: metres inside the land (> 0). A home island's is broken by coves and buttresses (calm at the
    # harbour, the roads down, the cove, and where something stands near the rim); an isle's keeps its drawn line
    if kind == "home":
        crag = (noise2(x, y, 6.0, 11 + seed) - 0.5) * 3.0 + (noise2(x, y, 15.0, 12 + seed) - 0.5) * 7.0 + (noise2(x, y, 40.0, 14 + seed, octaves=2) - 0.5) * 9.0
        calm_c = np.ones(x.shape)
        for pt in ports:
            q = pt["quay"]
            calm_c *= np.clip((np.hypot(x - (q[0] + q[2]) / 2, y - (q[1] + q[3]) / 2) - 36.0) / 14.0, 0.0, 1.0)
        for (_n, a, bb, hw, _s, _k) in ramps:
            calm_c *= 0.25 + 0.75 * np.clip((seg_dist(x, y, a, bb)[0] - hw - 14.0) / 14.0, 0.0, 1.0)
        for (cx, cy, r0, reach) in coves:
            calm_c *= 0.3 + 0.7 * np.clip((np.hypot(x - cx, y - cy) - 22.0) / 14.0, 0.0, 1.0)
        for k in keys:
            calm_c *= 0.3 + 0.7 * np.clip((np.hypot(x - BUILD[k][1], y - BUILD[k][2]) - 22.0) / 14.0, 0.0, 1.0)
        dl = sdist(x, y, coast) + crag * calm_c
    else:
        dl = sdist(x, y, coast) + ((noise2(x, y, 6.0, 11 + seed) - 0.5) * 3.0 + (noise2(x, y, 24.0, 12 + seed) - 0.5) * 6.0) * 0.4

    # ---- the land's own height
    dell = np.full(x.shape, np.nan)
    if kind == "home":
        hl = np.full(x.shape, PLAT)
        for i, (cx, cy, r0, reach) in enumerate(coves):                 # the cove: a dell that comes down to the strand, SMOOTH (the roads' sheet lies over
            d = np.hypot(x - cx, y - cy) + (noise2(x, y, 9.0, 61 + i + seed) - 0.5) * 6.0      # its quarter-block shelves, which read as a ploughed field)
            t = np.clip((d - r0) / reach, 0.0, 1.0)
            hc = COVE_Z + t * (PLAT - COVE_Z)
            hl = np.where(t <= 0.0, COVE_Z, np.where(t < 1.0, np.floor((hc - 0.03) / 0.25) * 0.25, hl))
            dell = np.where((t > 0.0) & (t < 1.0), hc, dell)
        # the sea cliffs: rock all round, 7 to 9 m of it from the water's edge up to the village's ground, in ragged
        # steps of a metre (no unit climbs them; the shore maker keeps a shore of rock as a cliff). None where the
        # land is low (the cove)
        rise = hl - FOOT_Z
        wf = np.where(rise > 1.5, (7.2 + (n1 - 0.5) * 2.6) * np.clip((rise - 1.0) / 2.5, 0.2, 1.0), 0.0)
        calm = np.ones(x.shape)
        for (_n, a, bb, hw, _s, _k) in ramps:
            calm *= np.clip((seg_dist(x, y, a, bb)[0] - hw - 2.0) / 8.0, 0.0, 1.0)
        d = dl + (n2 - 0.5) * 2.4 * calm
        prof = np.clip(d / np.maximum(wf, 1e-3), 0.0, 1.0)
        step = np.floor(prof * rise + shash(x, y, 2.0, 71 + seed, shear=0.4) * 0.9 + 0.1)
        h = np.where(d >= wf, hl, np.minimum(hl, FOOT_Z + np.clip(step, 0.0, None)))
        flank = (dl > 0) & (d < wf) & (rise > 1.5)
        open_top = (dl > 0) & (d >= wf)
    else:
        h = np.full(x.shape, ISLE_Z)
        flank = none.copy()
        open_top = dl > 0
    land0 = dl > 0

    # ---- the mines' crags (rock that rises in shelves, the mine in its face), the rocks that stand for the look
    tor = none.copy()
    for key in keys:
        if key not in TOR_R:
            continue
        tr, tseed = TOR_R[key]
        tx, ty = tor_of(key)
        base = BUILD[key][3]
        ang = np.arctan2(y - ty, x - tx)
        dt = np.hypot(x - tx, y - ty) - (n2 - 0.5) * 3.0 + 1.8 * np.sin(ang * 2 + 0.7 + tseed) + 1.2 * np.sin(ang * 3 + 2.1) + 0.8 * np.sin(ang * 5 + 4.0)
        m = dt < tr
        up = np.clip(tr - dt, 0.0, None)
        tq = 1.0 + np.floor(shash(x, y, 2.5, 430 + tseed) * 2.6)
        th = up / 1.5 + np.clip(up - 8.0, 0.0, None) * 0.9
        hh = np.where(m, np.maximum(h, base + np.clip(np.ceil(th / tq) * tq, 1.0, 9.0)), h)
        crest, reach, hseed = HILLS[key]
        mh = minehill.hill(x, y, BUILD[key][1], BUILD[key][2], BUILD[key][4], crest, reach, hseed, noise2(x, y, 7.0, 400 + hseed))
        hh = np.where(mh > 0, np.maximum(hh, base + mh), hh)
        h = np.where(land0, hh, h)
        tor |= (m | (mh > 0)) & land0
    for (tx, ty, tr, th_, tseed) in CRAGS:
        if not in_box((tx, ty), x, y):
            continue
        ang = np.arctan2(y - ty, x - tx)
        dt = np.hypot(x - tx, y - ty) - (n2 - 0.5) * 2.0 + 1.0 * np.sin(ang * 2 + tseed) + 0.7 * np.sin(ang * 3 + 2.1 * tseed)
        m = (dt < tr) & land0 & ~flank
        up = np.clip(tr - dt, 0.0, None)
        hh = np.clip(np.ceil((up / 1.3 + shash(x, y, 1.5, 440 + tseed) * 0.8)), 1.0, th_)
        h = np.where(m, h + hh, h)
        tor |= m

    # ---- the roads down to the harbour and the cove
    h, rfloor, rsurf, rshoulder, sheet = ramp_fields(x, y, h, tor)
    flank &= ~rshoulder & ~rfloor

    # ---- where the land ends; the quays
    dc = dl.copy()
    quay = none.copy()
    for pt in ports:
        quay |= in_rect(x, y, pt["quay"])
    dc = np.where(quay | (rfloor & (dl > -4.0)), np.maximum(dc, 3.0), dc)
    h = np.where(quay & ~rfloor, DOCK_Z, h)

    # ---- the rock the mines are set in, the buildings' pads
    pads = []
    for k in keys:
        if BUILD[k][0] == "SM_MineCliff":
            h = np.where(behind(k, x, y) & (dc > 0), np.maximum(h, BUILD[k][3] + 5.0), h)
    for k in keys:
        f = footprint(k, 1.0)
        pads.append(f)
        if BUILD[k][0] == "SM_MineCliff":
            h, _bay = minehill.embed(x, y, h, BUILD[k][1], BUILD[k][2], BUILD[k][3], BUILD[k][4])
        else:
            h = np.where(in_rect(x, y, f[:4]), f[4], h)
    for (mesh, cx, cy, yaw) in COTTAGES + [("SM_Windmill",) + m for m in MILLS]:
        if in_box((cx, cy), x, y):
            f = _foot(mesh, cx, cy, yaw, 0.75)
            pads.append(f + (PLAT,))
            h = np.where(in_rect(x, y, f), PLAT, h)

    # ---- the ponds: a bed under still water (SM_HavenSoundPonds), a rim of stones
    pond = none.copy()
    for i, (px, py, pr) in enumerate(ponds):
        ang = np.arctan2(y - py, x - px)
        pd = np.hypot(x - px, y - py) + (noise2(x, y, 5.0, 81 + i + seed) - 0.5) * 3.0 + 0.9 * np.sin(ang * 3 + 1.0 + i)
        pond |= pd < pr
    h = np.where(pond, PLAT - POND_DEEP, h)

    # ---- the sea: ragged ledges on the cliffs' edges, rocks in the water at their feet, the bed. A low shore keeps a
    # clean edge: the shore maker builds its beach (and takes low ledges and rocks for its own)
    land = dc > 0
    rocky = dilate(flank, 26)
    blk = shash(x, y, 1.5, 7 + seed, shear=0.4)
    blk2 = shash(x, y, 0.75, 9 + seed)
    keep_c = rfloor | dilate(quay, 8) | ~rocky
    cut1 = land & (dc < 1.3) & (blk > 0.62) & ~keep_c
    cut2 = land & (dc < 2.6) & (dc >= 1.3) & (blk > 0.8) & ~keep_c
    h = np.where(cut1, np.maximum(h - 1.0 - np.round(blk2 * 3.0) * 0.5, SEA + 0.5), h)
    h = np.where(cut2, np.maximum(h - 0.5 - np.round(blk2) * 0.5, SEA + 0.5), h)
    h = np.where(~land, SEABED, h)
    rocks = ~land & (dc > -3.2) & (blk > 0.55) & ~dilate(quay, 14) & rocky
    h = np.where(rocks, SEA - 0.5 + np.round(blk2 * 5.0) * 0.5 * (1.0 + dc / 3.2), h)
    deck = none.copy()
    for pt in ports:                                                        # the piers' planks (SM_Dock: 3 m wide, 9 m long, a head 8 x 3.5 m)
        (dx, dy), yaw = pt["dock"]
        a = math.radians(-yaw)
        lx = (x - dx) * math.cos(a) - (y - dy) * math.sin(a)
        ly = (x - dx) * math.sin(a) + (y - dy) * math.cos(a)
        deck |= ((np.abs(lx) <= 1.5) & (ly <= 0.25) & (ly >= -9.0)) | ((np.abs(lx) <= 4.0) & (ly <= -9.0) & (ly >= -12.5))

    # (the sheet lies only where the voxels are still the road's and its shoulders', or the dell's)
    sheet = np.where(np.isfinite(sheet), sheet, dell)
    sheet = np.where(np.isfinite(sheet) & land & (h == np.floor((sheet - 0.03) / 0.25) * 0.25), sheet, np.nan)
    rshoulder &= np.isfinite(sheet)
    roads, road_d = path_fields(x, y)
    path = (roads >= 0) | rfloor

    # ---- the surfaces
    s = np.zeros(x.shape, np.int8)
    drop = h - min_near(h, 2)
    rise2 = max_near(h, 2) - h
    tame = land & ~flank & ~tor
    s[tame & (noise2(x, y, 5.0, 43 + seed) > 0.86)] = DIRT
    s[tame & (noise2(x, y, 3.0, 63 + seed) > 0.88)] = MOSSY
    soil = none.copy()
    for (x0, y0, x1, y1, what, _g) in PLOTS:                                 # the plots' soil under the crops
        if what != "sheep" and in_box((x0, y0), x, y):
            soil |= in_rect(x, y, (x0 + 0.5, y0 + 0.5, x1 - 0.5, y1 - 0.5))
    s[soil & tame] = DIRT
    edge = tame & (drop >= 1.0) & (hs > 0.45)                                # the rim of a cliff: moss among the grass
    s[edge] = MOSSY
    cliff = flank | tor
    s[cliff] = np.where(hs[cliff] > 0.45, STONE, MOSSY)
    s[flank & (drop < 0.5) & (rise2 < 0.5) & (hs > 0.86)] = GRASS            # (a tuft on a ledge: the shore stays a shore of rock)
    s[tor & (drop < 0.5) & (rise2 < 0.5) & (hs > 0.5)] = GRASS
    rd = (roads >= 0) & tame
    s[rd] = roads[rd]
    rs = rsurf >= 0
    s[quay] = np.where(hs[quay] > 0.3, COBBLE, STONE)
    s[rs] = rsurf[rs]
    cut = cut1 | cut2
    s[cut] = np.where(hs[cut] > 0.5, STONE, MOSSY)
    bank = dilate(pond, 3) & ~pond & land                                    # the ponds: stones round them, a gravel bed
    s[bank & (hs > 0.3)] = np.where(hs[bank & (hs > 0.3)] > 0.62, STONE, MOSSY)
    s[pond] = np.where(hs[pond] > 0.5, GRAVEL, DIRT)
    s[rocks] = np.where(hs[rocks] > 0.6, MOSSY, STONE)
    s[~land & ~rocks] = GRAVEL
    s[(rise2 >= 2.0) & (s == GRASS) & tame & (hs > 0.5)] = MOSSY             # the foot of a crag
    rough = flank | tor | cut | pond
    return dict(h=h, s=s, dc=dc, dl=dl, land=land, sea=~land & ~rocks, rocks=rocks, flank=flank, tor=tor, quay=quay, deck=deck, pond=pond,
                rfloor=rfloor, shoulder=rshoulder, sheet=sheet, roads=roads, road_d=road_d, path=path, rough=rough, pads=pads, open=open_top & ~tor & ~pond)


LANDS = [("home", "west", COAST0, 0), ("home", "east", COAST1, 100)] + [("isle", n, poly, 200 + 50 * i) for i, (n, _c, poly) in enumerate(ISLES)]


def heights():
    X, Y = grid()
    h = np.full(X.shape, SEABED, np.float32)
    s = np.full(X.shape, GRAVEL, np.int8)
    dc = np.full(X.shape, -99.0, np.float32)
    dl = np.full(X.shape, -99.0, np.float32)
    sheet = np.full(X.shape, np.nan, np.float32)
    road_d = np.full(X.shape, 1e9, np.float32)
    names = ("land", "rocks", "flank", "tor", "quay", "deck", "pond", "rfloor", "shoulder", "path", "rough", "open")
    M = {k: np.zeros(X.shape, bool) for k in names}
    roads = np.full(X.shape, -1, np.int8)
    land_id = np.full(X.shape, -1, np.int8)
    pads = []
    boxes = []
    for li, (kind, name, coast, seed) in enumerate(LANDS):
        sl = poly_box(coast, 34.0)
        x, y = X[sl].astype(np.float64), Y[sl].astype(np.float64)
        r = shape(kind, coast, x, y, seed)
        h[sl] = r["h"]
        s[sl] = r["s"]
        dc[sl] = np.clip(r["dc"], -99.0, 99.0)
        dl[sl] = np.clip(r["dl"], -99.0, 99.0)
        sheet[sl] = r["sheet"]
        road_d[sl] = r["road_d"]
        roads[sl] = r["roads"]
        for k in names:
            M[k][sl] = r[k]
        land_id[sl] = np.where(r["land"], li, -1)
        pads += r["pads"]
        boxes.append(sl)
        print("havensound: %-5s %-5s land %6.0f m2, open ground %6.0f m2" % (kind, name, r["land"].sum() * CELL * CELL, r["open"].sum() * CELL * CELL))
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
    falls_top = np.where(M["pond"], PLAT - 0.25, np.nan).astype(np.float32)
    R = dict(falls=M["pond"], falls_top=falls_top, flank=M["flank"], tor=M["tor"], islet=islet, shoulder=M["shoulder"], brook=M["pond"])
    hazard = np.zeros(X.shape, bool)                                         # (no hidden walls on this map: the sea and the cliffs are its edges)
    return dict(X=X, Y=Y, h=h, s=s, land=land, dc=dc, dl=dl, sea=sea, rocks=M["rocks"], deck=M["deck"], quay=M["quay"], pond=M["pond"],
                wz=np.full(X.shape, np.nan, np.float32), path=M["path"], roads=roads, road_d=road_d, rfloor=M["rfloor"], pads=pads, hazard=hazard, R=R,
                rough=M["rough"], open=M["open"], sheet=sheet, top=top, land_id=land_id, boxes=boxes)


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
        r = {"A": 1.6, "B": 1.5, "C": 1.1, "D": 0.7}[kind] * scale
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
_COT_ = [_foot(m, x, y, yaw) for (m, x, y, yaw) in COTTAGES] + [_foot("SM_Windmill", x, y, yaw, 0.5) for (x, y, yaw) in MILLS]


def tree_blocked(x, y, kind, scale=1.0, margin=BUILD_MARGIN):
    """Would this tree stand in or right against a building (its footprint and its gate), a cottage or a plot?"""
    reach = TREE_CLEAR[kind] * scale + margin
    for k in BUILD:
        if rect_gap(x, y, _FOOT_[k]) < reach:
            return k
    for k, (gx, gy) in GATE.items():
        if math.hypot(x - gx, y - gy) < reach + 3.0:
            return k + " gate"
    for f in _COT_:
        if rect_gap(x, y, f) < reach:
            return "cottage"
    for p in PLOTS + ORCHARDS:
        if rect_gap(x, y, p[:4]) < reach * 0.6:
            return "plot"
    return None


def things(G, s):
    h = G["top"]
    sc = Scene(G, s)
    rng = np.random.default_rng(20261202)

    def cell(x, y):
        return int(np.clip((x + HALF) / CELL, 2, N - 3)), int(np.clip((y + HALF) / CELL, 2, N - 3))

    def level(x, y, r=2):
        i, j = cell(x, y)
        v = (G["h"][max(i - r, 0), j], G["h"][i, j], G["h"][min(i + r, N - 1), j], G["h"][i, max(j - r, 0)], G["h"][i, min(j + r, N - 1)])
        return max(v) - min(v) <= 0.0

    rects = [p[:4] for p in G["pads"]]

    def on_pad(x, y, pad=0.6):
        for (x0, y0, x1, y1) in rects:
            if x0 - pad < x < x1 + pad and y0 - pad < y < y1 + pad:
                return True
        for p in PLOTS + ORCHARDS:
            if p[0] - pad < x < p[2] + pad and p[1] - pad < y < p[3] + pad:
                return True
        return any(math.hypot(x - p[0], y - p[1]) < PLAZA_R + 0.8 for p in PLAZAS)

    def free(x, y, r, path_gap=0.5, allow_pad=False, lvl=True):
        i, j = cell(x, y)
        if s[i, j] in (COBBLE, PLANK, GRAVEL) or not G["land"][i, j] or G["rough"][i, j] or G["quay"][i, j] or G["rfloor"][i, j]:
            return False
        if G["road_d"][i, j] < path_gap + r or (lvl and not np.isfinite(G["sheet"][i, j]) and not level(x, y, max(1, int(r / CELL)))):
            return False
        if not allow_pad and on_pad(x, y, 0.4 + r):
            return False
        return not sc.solid.hits(x, y, r)

    # ---- the buildings (with what their sidecars ask to have placed with them), the plazas' banners
    for key, (mesh, x, y, z, yaw, team) in BUILD.items():
        sc.building(mesh, x, y, z - 0.01, yaw, team, tags=(["Mounded"] if mesh == "SM_MineCliff" else None))
        f = footprint(key)
        sc.solid.append(((f[0] + f[2]) / 2, (f[1] + f[3]) / 2, max(f[2] - f[0], f[3] - f[1]) / 2 + 0.5))
    for pt in PORTS:                                                      # the harbours: the pier and its ship, what stands on the quay
        (dx, dy), dyaw = pt["dock"]
        sc.building("SM_Dock", dx, dy, DOCK_Z, dyaw, pt["team"])
        ship = sc.add(SHIP, pt["ship"][0], pt["ship"][1], pt["ship"][2], z=SEA, group="props", tags=["TroopShip:%d" % pt["team"]])
        ship["cloth"] = pt["team"]
        for (mesh, x, y, z, yaw) in pt["things"]:
            sc.add(mesh, x, y, yaw, z=z, group="port", r=3.0, team=pt["team"])
    sc.add("SM_PlazaBanner", PLAZA0[0], PLAZA0[1], z=PLAT, r=1.3, team=0)
    sc.add("SM_PlazaBanner", PLAZA1[0], PLAZA1[1], z=PLAT, r=1.3, team=1)
    for k in NEUTRAL_MINES:                                               # a purple banner either side of every free vein's mouth
        for along in (-6.0, 9.2):
            x, y = front(k, 1.6, along)
            sc.add("SM_NeutralBanner", x, y, BUILD[k][4], z=ground(h, x, y), group="props", r=0.6)

    # ---- the cottages (scenery: "plain", no tags) and their dooryards
    for (mesh, x, y, yaw) in COTTAGES:
        it = sc.add(mesh, x, y, yaw, z=PLAT - 0.01, group="buildings", r=3.6)
        it["plain"] = True
        for along, m in ((-2.2, "SM_FlowerPlanter"), (2.3, "SM_Barrel")):
            px, py = _front(mesh, x, y, yaw, 0.55, along)
            sc.add(m, px, py, yaw, z=PLAT, group="village", r=0.5)
        bx, by = rot(3.9, 0.6, yaw)
        sc.add("SM_HayBale" if mesh.endswith("_A") else "SM_Crate", x + bx, y + by, yaw + 20.0, z=PLAT, group="village", r=0.6)

    # ---- the windmills (their sails turn: tag Spin), the wells, the hay carts
    for (x, y, yaw) in MILLS:
        it = sc.add("SM_Windmill", x, y, yaw, z=PLAT - 0.01, group="buildings", r=4.6)
        it["plain"] = True
        hub = meta("SM_Windmill").get("hub", [0.0, -2.9375, 7.5])
        hx, hy = rot(hub[0], hub[1], yaw)
        sc.add("SM_Windmill_Sails", x + hx, y + hy, yaw, z=PLAT + hub[2], group="buildings", tags=["Spin"])
        for (dx, dy, m, r_) in ((-4.6, -2.4, "SM_Sacks", 0.8), (4.4, -3.0, "SM_Barrel", 0.5), (5.0, 1.0, "SM_HayBale", 0.6)):
            px, py = rot(dx, dy, yaw)
            sc.add(m, x + px, y + py, yaw + 15.0, z=PLAT, group="village", r=r_)
    for (x, y, yaw) in WELLS:
        sc.add("SM_Well", x, y, yaw, z=PLAT, group="village", r=1.8)
    for (x, y, yaw) in CARTS:
        sc.add("SM_HayCart", x, y, yaw, z=PLAT, group="farm", r=1.9)

    # ---- the orchards
    for (x0, y0, x1, y1, gs) in ORCHARDS:
        cx, cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0
        sc.fence((x0, y0, x1, y1), PLAT, (gs, cx - 1.0, cx + 1.0) if gs in "sn" else (gs, cy - 1.0, cy + 1.0))
        nx, ny = int((x1 - x0 - 2.0) // 3.6) + 1, int((y1 - y0 - 2.0) // 3.6) + 1
        for i in range(nx):
            for j in range(ny):
                tx = x0 + 1.6 + i * (x1 - x0 - 3.2) / max(nx - 1, 1) + rng.uniform(-0.2, 0.2)
                ty = y0 + 1.6 + j * (y1 - y0 - 3.2) / max(ny - 1, 1) + rng.uniform(-0.2, 0.2)
                sc.tree("D", tx, ty, float(rng.integers(0, 4)) * 90.0, float(rng.uniform(0.62, 0.74)), "forest", PLAT)
        sc.add("SM_Crate", x0 + 1.0, y0 - 0.9, 20.0, z=PLAT, group="farm", r=0.5)
        sc.add("SM_Barrel", x0 + 2.2, y0 - 0.8, 0.0, z=PLAT, group="farm", r=0.5)

    # ---- the fenced plots: wheat, greens, sheep
    def crops(x0, y0, x1, y1, z, mesh="SM_Wheat", step=1.0, scale=(0.92, 1.1), jitter=0.06):
        nx, ny = max(1, int(round((x1 - x0) / step))), max(1, int(round((y1 - y0) / step)))
        for i in range(nx):
            for j in range(ny):
                x = x0 + (i + 0.5) * (x1 - x0) / nx + rng.uniform(-jitter, jitter)
                y = y0 + (j + 0.5) * (y1 - y0) / ny + rng.uniform(-jitter, jitter)
                m = mesh if isinstance(mesh, str) else mesh[(i if len(mesh) < 4 else j) % len(mesh)]
                sc.add(m, x, y, float(rng.integers(0, 4)) * 90.0 + rng.uniform(-8, 8), float(rng.uniform(*scale)), z=z, group="plants")

    for (x0, y0, x1, y1, what, gs) in PLOTS:
        cx, cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0
        gap = (gs, cx - 1.0, cx + 1.0) if gs in "sn" else (gs, cy - 1.0, cy + 1.0)
        sc.fence((x0, y0, x1, y1), PLAT, gap)
        if what == "wheat":
            crops(x0 + 0.7, y0 + 0.7, x1 - 0.7, y1 - 0.7, PLAT)
        elif what == "greens":
            crops(x0 + 0.8, y0 + 0.8, x1 - 0.8, y1 - 0.8, PLAT, mesh=["SM_Bush_C", "SM_Flowers_B", "SM_Bush_C", "SM_Flowers_D", "SM_GrassTuft_C"],
                  step=0.9, scale=(0.55, 0.7), jitter=0.03)
        else:
            nsh = 3 if (x1 - x0) * (y1 - y0) < 70.0 else 5
            for k in range(nsh):
                sc.add("SM_Sheep" if k % 3 else "SM_Pig", cx + rng.uniform(-0.3, 0.3) * (x1 - x0), cy + rng.uniform(-0.3, 0.3) * (y1 - y0), float(rng.uniform(0, 360)), z=PLAT, group="farm", r=0.6)
            sc.add("SM_Trough", x0 + 1.2, y1 - 0.9, 0.0, z=PLAT, group="farm", r=0.8)
            sc.add("SM_HayStack", x1 - 1.3, y0 + 1.1, 15.0, z=PLAT, group="farm", r=0.9)

    # ---- clutter set by hand: by the castles, the mines, the plots, the harbours, the junctions
    f0, f1 = footprint("farm0b"), footprint("farm1a")
    clutter = [
        ("SM_FlowerPlanter", front("castle0", 1.0, -3.6), 0), ("SM_FlowerPlanter", front("castle0", 1.0, 3.6), 0),
        ("SM_FlowerPlanter", front("castle1", 1.0, -3.6), 0), ("SM_FlowerPlanter", front("castle1", 1.0, 3.6), 0),
        ("SM_Signpost", w(27.0, 16.0), 200), ("SM_Signpost", w(-10.5, -24.0), 110), ("SM_Signpost", w(-31.5, 29.5), 20),
        ("SM_Signpost", e(-25.5, -15.0), 160), ("SM_Signpost", e(-9.0, 10.5), 60), ("SM_Signpost", e(27.5, -49.5), 250),
        ("SM_HayStack", (f0[2] + 2.4, f0[1] + 6.0), 100), ("SM_HayStack", (f0[2] + 2.0, f0[1] + 10.5), 75), ("SM_HayBale", (f0[2] + 3.2, f0[1] + 13.5), 20),
        ("SM_HayStack", (f1[0] - 2.4, f1[1] + 6.0), 80), ("SM_HayStack", (f1[0] - 2.0, f1[1] + 10.5), 105), ("SM_HayBale", (f1[0] - 3.2, f1[1] + 13.5), 160),
        ("SM_HayStack", w(22.5, -40.0), 30), ("SM_HayBale", w(23.2, -36.5), 80), ("SM_Sacks", w(8.5, -40.5), 10), ("SM_Barrel", w(8.5, -28.6), 0),
        ("SM_HayStack", e(-35.5, 28.5), 30), ("SM_Sacks", e(-36.0, 14.5), 10), ("SM_HayBale", e(67.5, 7.5), 80), ("SM_Barrel", e(68.0, 10.5), 0),
        ("SM_Crate", w(-14.2, 6.5), 15), ("SM_Barrel", w(-13.0, 8.5), 0), ("SM_Sacks", w(-2.5, 10.2), 30),
        ("SM_Crate", e(19.5, 26.5), 15), ("SM_Barrel", e(8.5, 34.5), 0), ("SM_Sacks", e(19.5, 34.0), 30),
        ("SM_Barrel", PORTS[0]["at"](-6.0, 2.0), 0), ("SM_Crate", PORTS[0]["at"](-7.4, 2.4), 15), ("SM_CrateStack", PORTS[0]["at"](-12.0, 3.0), 0),
        ("SM_Barrel", PORTS[1]["at"](-6.0, 2.0), 0), ("SM_Crate", PORTS[1]["at"](-7.4, 2.4), 15), ("SM_CrateStack", PORTS[1]["at"](-12.0, 3.0), 0),
    ]
    for k in MINES:
        yaw = BUILD[k][4]
        clutter += [("SM_MineCart", front(k, 1.0, 3.0), yaw), ("SM_Barrel", front(k, 0.6, -3.0), 0), ("SM_Crate", front(k, 1.2, -4.0), 30)]
    for (mesh, (x, y), yaw) in clutter:
        sc.add(mesh, x, y, yaw, r=0.9)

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

    # ---- lantern posts along the cobbled ways, alternating sides; tall ones round the plazas, at the heads and feet
    # of the roads down and along them
    for pts, wd, surf in PATHS:
        if surf != COBBLE or wd < 1.4:
            continue
        cv = _curve(pts, 5) if len(pts) > 2 else pts
        run, side = 9.0, 1
        for a, b in zip(cv[:-1], cv[1:]):
            Ln = math.hypot(b[0] - a[0], b[1] - a[1])
            ux, uy = (b[0] - a[0]) / max(Ln, 1e-6), (b[1] - a[1]) / max(Ln, 1e-6)
            d = 0.0
            while d < Ln:
                if run >= 17.0:
                    x, y = a[0] + ux * d - uy * side * (wd + 0.9), a[1] + uy * d + ux * side * (wd + 0.9)
                    if free(x, y, 0.45, 0.2):
                        sc.add("SM_LanternPost", x, y, r=1.0)
                        run, side = 0.0, -side
                d += 0.5
                run += 0.5
    for P in PLAZAS:
        for k in range(4):
            a = math.radians(45.0 + 90.0 * k)
            x, y = P[0] + (PLAZA_R + 0.6) * math.cos(a), P[1] + (PLAZA_R + 0.6) * math.sin(a)
            if not sc.solid.hits(x, y, 0.4, 0.5):
                sc.add("SM_LanternPost_Tall", x, y, yaw=math.degrees(math.atan2(P[1] - y, P[0] - x)) + 90.0, r=1.0)
    side = 1
    for (name, a, b, hw, _sf, _k) in RAMPS:
        Ln = math.hypot(b[0] - a[0], b[1] - a[1])
        ux, uy = (b[0] - a[0]) / Ln, (b[1] - a[1]) / Ln
        face = math.degrees(math.atan2(uy, ux))
        d = 3.0 if name.endswith(("a", "0", "1")) else 9.0
        while d < Ln - 2.0:
            x, y = a[0] + ux * d - uy * side * (hw - 0.5), a[1] + uy * d + ux * side * (hw - 0.5)
            sc.add("SM_LanternPost_Tall" if name.startswith("port") else "SM_LanternPost", x, y, yaw=face + (0.0 if side > 0 else 180.0), r=0.8)
            side = -side
            d += 11.0 if name.startswith("port") else 13.0
    for pt in PORTS:                                                      # a banner of the side's cloth either side of the road's foot (scenery)
        for a_ in (-4.6, 8.6):
            x, y = pt["at"](a_, 1.3)
            it = sc.add("SM_PlazaBanner", x, y, pt["yaw"], z=DOCK_Z, group="village", r=1.2)
            it["cloth"] = pt["team"]
            it["plain"] = True

    # ---- lily pads on the ponds
    for (px, py, pr) in PONDS:
        got = 0
        for _ in range(400):
            if got >= 14:
                break
            a, rr = rng.uniform(0, 2 * math.pi), pr * math.sqrt(rng.uniform(0.0, 0.8))
            x, y = px + rr * math.cos(a), py + rr * math.sin(a)
            i, j = cell(x, y)
            if G["pond"][i, j] and G["pond"][i + 3, j] and G["pond"][i - 3, j] and G["pond"][i, j + 3] and G["pond"][i, j - 3]:
                sc.add("SM_LilyPad_A" if got % 3 else "SM_LilyPad_B", x, y, float(rng.uniform(0, 360)), float(rng.uniform(0.9, 1.5)), z=PLAT - 0.25 + 0.02, group="plants")
                got += 1

    # ---- trees: the groves and the single ones set by hand, then a ring of them along the cliffs' tops, some on
    # each isle and a tree or two on the bigger islets
    count = dict(A=0, B=0, C=0, D=0)
    near_trees = []

    def plant(kind, x, y, gap, path_gap=2.2, group="forest"):
        rad = {"A": 1.6, "B": 1.5, "C": 1.1, "D": 0.7}[kind]
        scale = float(rng.uniform(0.85, 1.1))
        if not free(x, y, rad + 0.6, path_gap) or tree_blocked(x, y, kind, scale) or any(math.hypot(x - ax, y - ay) < 8.0 for (ax, ay) in APRONS):
            return False
        if any(math.hypot(x - cx, y - cy) < r0 + 7.0 for (cx, cy, r0, _r) in COVES):      # (the strand stays open: troops land there)
            return False
        if any(math.hypot(x - a, y - b) < gap for (a, b) in near_trees[-400:]):
            return False
        sc.tree(kind, x, y, float(rng.integers(0, 4)) * 90.0, scale, group)
        near_trees.append((x, y))
        count[kind] += 1
        return True

    for (x, y, kind) in TREES:
        if not plant(kind, x, y, 3.0, 1.2):
            print("havensound: the tree set at (%.0f, %.0f) has no room" % (x, y))
    for (gx, gy, gr, n, kinds) in GROVES:
        got, tries = 0, 0
        while got < n and tries < 4000:
            tries += 1
            a, rr = rng.uniform(0, 2 * math.pi), gr * math.sqrt(rng.uniform(0.0, 1.0))
            if plant(kinds[got % len(kinds)], gx + rr * math.cos(a), gy + rr * math.sin(a), 4.2):
                got += 1
    dl = G["dl"]

    def yard(x, y):
        return any(math.hypot(x - yx, y - yy) < yr for (yx, yy, yr) in YARDS)

    for li, (kind, name, coast, seed) in enumerate(LANDS):                 # the rim: where the cliff's top (or the isle's inner shore) is
        x0, x1 = min(p[0] for p in coast), max(p[0] for p in coast)
        y0, y1 = min(p[1] for p in coast), max(p[1] for p in coast)
        want = 46 if kind == "home" else 9
        lo, hi = (11.0, 21.0) if kind == "home" else (8.0, 16.0)
        got, tries = 0, 0
        while got < want and tries < 30000:
            tries += 1
            x, y = rng.uniform(x0, x1), rng.uniform(y0, y1)
            i, j = cell(x, y)
            if not (lo < dl[i, j] < hi) or yard(x, y) or noise2(np.array(x), np.array(y), 30.0, 811 + seed) < 0.42:
                continue
            if plant(str(rng.choice(["D", "D", "D", "C"])), x, y, 5.0):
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

    # ---- undergrowth and rocks, land by land (so each has its share): rocks and bushes along the rims and by the
    # crags, flowers in drifts, grass everywhere
    def scatter(sl, n, meshes, r, group, gap, scale=(0.9, 1.15), where=None, solid=False):
        X, Y = G["X"], G["Y"]
        xa, xb = float(X[sl[0].start, 0]), float(X[sl[0].stop - 1, 0])
        ya, yb = float(Y[0, sl[1].start]), float(Y[0, sl[1].stop - 1])
        placed, t = [], 0
        while len(placed) < n and t < n * 60:
            t += 1
            x, y = rng.uniform(xa, xb), rng.uniform(ya, yb)
            if where and not where(x, y):
                continue
            if not free(x, y, r, 0.3) or any(math.hypot(x - a, y - b) < gap for a, b in placed[-200:]):
                continue
            placed.append((x, y))
            yaw = float(rng.uniform(0, 360)) if group != "rocks" else float(rng.integers(0, 4)) * 90.0
            sc.add(str(rng.choice(meshes)), x, y, yaw, float(rng.uniform(*scale)), group=group, r=r if solid else None)

    def rim(x, y):
        i, j = cell(x, y)
        return dl[i, j] < 22.0 or bool(dilated_tor[i, j])

    def drift(x, y):
        return float(noise2(np.array(x), np.array(y), 22.0, 977)) > 0.5

    dilated_tor = np.zeros(G["h"].shape, bool)
    for sl in G["boxes"]:
        dilated_tor[sl] = dilate(G["R"]["tor"][sl], 24)
    for li, (kind, name, coast, seed) in enumerate(LANDS):
        sl = G["boxes"][li]
        big = kind == "home"
        scatter(sl, 34 if big else 12, ["SM_Rock_A", "SM_Rock_B", "SM_Rock_B", "SM_Rock_C", "SM_Rock_C", "SM_Rock_D", "SM_Rock_E"], 1.5, "rocks", 6.0, scale=(0.7, 1.0), solid=True, where=rim)
        scatter(sl, 230 if big else 60, ["SM_Bush_A", "SM_Bush_A", "SM_Bush_B", "SM_Bush_B", "SM_Bush_C"], 0.8, "plants", 2.2, scale=(0.8, 1.25), where=rim)
        scatter(sl, 1500 if big else 330, ["SM_Flowers_A", "SM_Flowers_B", "SM_Flowers_C", "SM_Flowers_D"], 0.3, "plants", 0.9, where=drift)
        scatter(sl, 3400 if big else 700, ["SM_GrassTuft_A", "SM_GrassTuft_B", "SM_GrassTuft_C", "SM_GrassTuft_C"], 0.3, "plants", 0.6, scale=(0.9, 1.5))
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
        blocked[box(f[0], f[1], f[2], f[3])[0].start // 2:box(f[0], f[1], f[2], f[3])[0].stop // 2, box(f[0], f[1], f[2], f[3])[1].start // 2:box(f[0], f[1], f[2], f[3])[1].stop // 2] = True
    hh = np.maximum(np.maximum(G["top"][0::2, 0::2], G["top"][1::2, 0::2]), np.maximum(G["top"][0::2, 1::2], G["top"][1::2, 1::2]))
    dk = G["deck"][0::2, 0::2] | G["deck"][1::2, 1::2]                        # the piers' planks
    hh = np.where(dk, DOCK_Z, hh)
    wet = (hh < SEA) & ~dk
    return ~blocked & ~wet, hh, X, Y


def check(G, verbose=False):
    """Walking distances (metres, shortest routes over the ground) from each castle's door to its mines, farms, tower,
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
    nodes = {k: node(v) for k, v in pts.items()}
    src = [nodes["castle0"], nodes["castle1"], nodes["isle_mid"], nodes["isle_north"], nodes["isle_south"]]
    D = dijkstra(graph, directed=False, indices=src)

    def d(t, k):
        if nodes[k] is None:
            return None
        v = float(D[t, nodes[k]])
        return None if not math.isfinite(v) else round(v, 1)

    rep = dict(player={k: d(0, k) for k in ("mine0", "vein0", "tower0", "farm0a", "farm0b", "quay0", "pier0", "cove0", "isle_mid", "castle1")},
               enemy={k: d(1, k) for k in ("mine1", "vein1", "tower1", "farm1a", "farm1b", "quay1", "pier1", "cove1", "isle_mid", "castle0")},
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
        places=dict(plaza=PLAZA0, plaza1=PLAZA1, glade=SHRINE, shrine=SHRINE, island=(0.0, 0.0),
                    ports=[dict(team=pt["team"], quay=pt["quay"], dock=pt["dock"][0], yaw=pt["dock"][1], ship=pt["ship"]) for pt in PORTS],
                    ramps={r[0]: dict(foot=r[2] if r[1][2] > r[2][2] else r[1], head=r[1] if r[1][2] > r[2][2] else r[2], half_width=r[3]) for r in RAMPS},
                    coves=COVES, ponds=PONDS, isles=[dict(name=n, middle=c) for (n, c, _p) in ISLES], islets=ISLETS,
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


def debug(layout, G, s, path=None, K=2):
    """The plan from above (north up), 2 px per metre: surfaces, heights, buildings, trees, things."""
    from PIL import Image, ImageDraw
    h = G["h"][::K, ::K]
    ss = s[::K, ::K]
    cols = np.array([(96, 150, 50), (190, 160, 110), (140, 100, 60), (120, 120, 120), (150, 150, 150), (110, 140, 100), (200, 140, 70), (240, 244, 250)], np.uint8)
    shade = 0.80 + 0.03 * np.clip(h, -4, 10)
    shade = shade + np.clip((np.roll(h, 1, 0) - np.roll(h, -1, 0)) * -0.07 + (np.roll(h, 1, 1) - np.roll(h, -1, 1)) * 0.07, -0.3, 0.3)
    rgb = cols[ss].astype(np.float32) * shade[:, :, None]
    rgb[G["sea"][::K, ::K]] = (40, 90, 160)
    rgb[G["pond"][::K, ::K]] = (90, 160, 230)
    sh = np.isfinite(G["sheet"][::K, ::K])
    rgb[sh & ~np.roll(sh, 1, 0)] = (255, 255, 0)
    img = np.clip(rgb, 0, 255).astype(np.uint8).transpose(1, 0, 2)[::-1]
    S = CELL * K
    im = Image.fromarray(img)
    dr = ImageDraw.Draw(im)

    def px(x, y):
        return ((x + HALF) / S, (HALF - y) / S)

    for it in layout["instances"]:
        x, y, _z = it["pos"]
        if it["mesh"].endswith("_Leaves"):
            kind = it["mesh"].split("_")[-2]
            r = {"A": 6.5, "B": 6.5, "C": 4.2, "D": 2.4}.get(kind, 2) * it.get("scale", 1.0) / S
            c = px(x, y)
            g = {"A": (22, 78, 30), "B": (26, 84, 34), "C": (34, 98, 38), "D": (44, 112, 44)}[kind]
            dr.ellipse([c[0] - r, c[1] - r, c[0] + r, c[1] + r], fill=g, outline=(18, 60, 22))
        elif it["mesh"].startswith("SM_Wheat"):
            c = px(x, y)
            dr.point(c, fill=(230, 200, 60))
        elif it["mesh"].startswith("SM_Fence"):
            c = px(x, y)
            dr.point(c, fill=(90, 60, 30))
        elif not it["mesh"].startswith(("SM_Tree", "SM_Grass", "SM_Flowers", "SM_Bush")):
            c = px(x, y)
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
    path = path or os.path.join(ROOT, "Saved", "havensound_plan.png")
    im.save(path)
    for name, c, half in (("west", C0, 140.0), ("east", C1, 140.0), ("mid", (0.0, 0.0), 80.0)):
        a, b = px(c[0] - half, c[1] + half), px(c[0] + half, c[1] - half)
        im.crop((int(a[0]), int(a[1]), int(b[0]), int(b[1]))).resize((1120, 1120), Image.LANCZOS).save(path.replace(".png", "_%s.png" % name))
    print(path)


if __name__ == "__main__":
    L, G_all, S = build(write="--dry" not in sys.argv, verbose="--check" in sys.argv or "--debug" in sys.argv)
    if "--debug" in sys.argv:
        debug(L, G_all, S)
