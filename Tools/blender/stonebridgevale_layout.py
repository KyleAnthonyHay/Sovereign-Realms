"""Stonebridge Vale: the fifth battle map (L_StonebridgeVale), after the owner's concept (Saved/AgentRefs: the river
valley picture, 2026-11-29): a green valley with pine woods between snowy mountains, a river in a rocky gorge that
winds through the middle and falls into the sea, two stone bridges, a castle town with a walled harbour for each
side, gold mines in the rock and old ruins in the middle. Pure numpy (+ scipy for the balance report, when it is
there); writes SourceArt/stonebridgevale.json and SourceArt/stonebridgevale_terrain.npz (heights, surfaces, the hazard
map, the water).

    Tools/.venv/Scripts/python Tools/blender/stonebridgevale_layout.py [--debug] [--balance] [--no-trees]
                              (--debug: Saved/stonebridgevale_plan.png, the plan from above; --balance: the routes)

Written from realmv3_layout.py (the same conventions: world metres, +X east, +Y north, +Z up; the same contract with
the game) and highland_layout.py (the river and its bridges). Everything in it is seeded.

  the land      512 m square with the sea all round it (the troop ships sail round the coast): mountains along the
                north and the west and in the south-east corner, snow on their tops; nobody climbs them
  the river     two streams out of the northern mountains, each in a gorge 2.5 m deep: the Westwater (a brook down the
                west) and the Stonebridge river (down the east and round the south of the middle). They meet in the
                south-west and fall 3.5 m over the cliff into the sea's inlet. So the land is in three pieces: the
                player's (west and south-west), the enemy's (east and south), and the middle between the streams
  the bridges   TWO stone bridges over each stream (SM_StoneBridge, 12 m long, 5 m of road): the only ways by land
                between a side and the middle, and so between the two sides. The west and the east bridge on the
                straight road between the castles; since 2026-11-30 (the owner: "not just one choke point") the
                NORTH bridge over the Westwater, 94 m upstream of the west one, and the SOUTH bridge over the river,
                74 m downstream of the east one: a way round for each side
  the middle    level ground to build on, ONE neutral mine in a knoll of rock at the map's centre (the owner,
                2026-11-30: one contested mine in the middle; there were two side by side, and one far off on each
                bank), the old ruins south of it and in a glade to the north
  each side     its castle, a watch tower, two farms (real ones: the side's own from the start), its home mine in a
                crag, a walled harbour (a quay under a stone wall with two towers, a stair down to it, the pier, the
                side's troop ship)
  the woods     everything else: thick wood on a rolling floor nobody walks on (behind the hidden walls and the lid,
                as on Realm v3), so the roads, the meadows and the bridges are the map
  from the sea  each harbour's quay, and an old stone landing on each side's coast, where the other side's troop
                ship can put its troops ashore
The two sides are not each other's mirror; balance() measures the walks.
"""
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import stonebridgevale_cam as C
import minehill
import town_layout as T
from town_layout import seg_dist, dist_polyline, in_poly, in_rect, meta, rot, hash2, noise2

ROOT = T.ROOT
OUT = T.OUT
MESHES = T.MESHES
NAME = "stonebridgevale"
TITLE = "Stonebridge Vale"
MAP = "/Game/Maps/L_StonebridgeVale"

CELL = 0.25
HALF = 256.0                      # the land's square is 512 m
N = int(2 * HALF / CELL)
ZMIN = -8.0
TOP = 120.0
SEA = -4.0                        # the sea
WAT = SEA
SEABED = -6.0
RIVER = -0.5                      # the streams' surface (above the fall)
LOW_Z = 0.0                       # the two harbour towns' ground
MID_Z = 2.0                       # the valley's
DOCK_Z = SEA + 1.0                # the quays, the piers and the landings

SURF = T.SURF + ["snow"]
GRASS, COBBLE, DIRT, GRAVEL, STONE, MOSSY, PLANK, SNOW = range(8)


# ---------------------------------------------------------------------------------------------------- noise

def shash(X, Y, size, seed, shear=0.0):
    """A random number 0 .. 1 per block of `size` metres (the rows pushed along by `shear` blocks each)."""
    j = np.floor(Y / size)
    return hash2(np.floor((X + shear * size * j) / size), j, seed)


def fbm(X, Y, scale, seed, octaves=4, gain=0.5):
    """Layered value noise, -1 .. 1."""
    out = np.zeros(np.shape(X))
    amp, tot = 1.0, 0.0
    for o in range(octaves):
        out += (noise2(X, Y, scale / (2 ** o), seed + 13 * o, octaves=1) * 2.0 - 1.0) * amp
        tot += amp
        amp *= gain
    return out / tot


def ridged(X, Y, scale, seed, octaves=4, gain=0.5):
    """A ridged sum, 0 .. 1 (sharp crests, smooth feet)."""
    out = np.zeros(np.shape(X))
    amp, tot, w = 1.0, 0.0, 1.0
    for o in range(octaves):
        r = 1.0 - np.abs(noise2(X, Y, scale / (2 ** o), seed + 17 * o, octaves=1) * 2.0 - 1.0)
        r = r * r * w
        w = np.clip(r * 2.0, 0.0, 1.0)
        out += r * amp
        tot += amp
        amp *= gain
    return out / tot


def warp(X, Y, amp, scale, seed):
    """Domain warping: every place is looked up a little way off."""
    def raw(sd):
        return (noise2(X, Y, scale, sd, 1) * 2.0 - 1.0) * (2.0 / 3.0) + (noise2(X, Y, scale / 2.0, sd + 13, 1) * 2.0 - 1.0) / 3.0
    return X + amp * raw(seed), Y + amp * raw(seed + 53)


def sup(X, Y, cx, cy, rx, ry, p=2.5):
    """Metres inside a rounded rectangle (a superellipse), roughly: > 0 inside."""
    e = ((np.abs(X - cx) / rx) ** p + (np.abs(Y - cy) / ry) ** p) ** (1.0 / p)
    return (1.0 - e) * min(rx, ry)


def rect_dist(X, Y, r):
    """Metres outside a rectangle (0 inside)."""
    return np.hypot(np.maximum(np.maximum(r[0] - X, X - r[2]), 0.0), np.maximum(np.maximum(r[1] - Y, Y - r[3]), 0.0))


# ---------------------------------------------------------------------------------------------------- the plan

# ---- the coast (counter-clockwise from the south-west corner). Straight at the two harbours and the two landings.
COAST = [
    (-236, -206), (-212, -212), (-190, -206), (-184, -204), (-124, -204), (-118, -206), (-96, -212), (-74, -206), (-60, -196),
    # the inlet: its west bank northwards, its head (the fall), its east bank back south
    (-57, -172), (-59, -148), (-54, -133), (-46, -128), (-36, -131), (-30, -148), (-27, -172), (-22, -198),
    (0, -210), (40, -216), (90, -218), (140, -220), (190, -224), (228, -218),
    (238, -180), (234, -130), (238, -90), (233, -60), (233, -20), (228, 0), (214, 18), (206, 36), (204, 48), (204, 112),
    (210, 128), (224, 140), (232, 146), (232, 188), (236, 210), (232, 232),
    (180, 238), (100, 240), (0, 242), (-100, 240), (-180, 238), (-232, 234),
    (-238, 180), (-234, 120), (-238, 60), (-236, 22), (-236, -44), (-240, -80), (-236, -140), (-238, -180)]
FALLS = (-46.0, -129.0)           # where the river goes over the cliff into the inlet
ISLETS = [(-250.0, -110.0, 4.0), (120.0, -246.0, 4.5), (252.0, -150.0, 3.5), (250.0, 30.0, 4.0), (-120.0, 258.0, 4.0), (-262.0, 120.0, 3.5)]

# ---- the two harbour towns' low ground (LOW_Z; the valley is at MID_Z): x, y, half sizes
LOWS = [(-170.0, -128.0, 50.0, 78.0), (176.0, 100.0, 52.0, 64.0)]


def base_field(X, Y):
    """The level of the open ground: LOW_Z in the two harbour towns, rising over twenty metres to MID_Z."""
    d = np.full(np.shape(X), -1e9)
    for (cx, cy, rx, ry) in LOWS:
        d = np.maximum(d, sup(X, Y, cx, cy, rx, ry, 2.6))
    t = np.clip(-d / 20.0, 0.0, 1.0)
    return LOW_Z + (MID_Z - LOW_Z) * t * t * (3.0 - 2.0 * t)


def zb(x, y):
    """The open ground's level at a place, to the quarter block."""
    return float(np.round(float(base_field(np.array(float(x)), np.array(float(y)))) / 0.25) * 0.25)


# ---- the mountains: crest lines (x, y, how high the crest stands over the valley, half width of the massif)
RANGES = [
    # the north and the west: from the west coast round the north-west corner and along the north coast
    [(-246, 34, 10, 12), (-244, 62, 22, 22), (-234, 112, 40, 34), (-214, 176, 64, 46), (-170, 216, 68, 46), (-110, 228, 46, 34), (-52, 226, 40, 30),
     (0, 230, 58, 38), (52, 230, 54, 36), (112, 236, 36, 28), (180, 240, 28, 22), (246, 236, 22, 18)],
    # the south-east: down the east coast, round the corner and along the south coast to the inlet
    [(248, -64, 16, 16), (236, -122, 42, 32), (212, -178, 62, 44), (160, -212, 54, 40), (100, -218, 38, 30), (40, -218, 44, 30), (-6, -214, 26, 20)],
]
SNOW_LINE = 27.0                  # metres over the valley: snow lies on what is level above it, and on everything 5 m higher

# ---- the streams. Each stretch: (points, half width). Narrow where a bridge crosses.
BRIDGE_W = (-100.0, -10.0)        # the bridges' middles; both run east-west (yaw 90), 12 m long
BRIDGE_E = (100.0, 34.0)
BRIDGE_N = (-111.0, 84.0)         # the north bridge: over the Westwater, upstream (the player's way round)
BRIDGE_S = (100.0, -40.0)         # the south bridge: over the river, downstream (the enemy's way round)
BRIDGES = dict(west=BRIDGE_W, east=BRIDGE_E, north=BRIDGE_N, south=BRIDGE_S)
STREAM_BRIDGES = dict(westwater=("west", "north"), river=("east", "south"))     # which bridges cross which stream
BRIDGE_MESH = "SM_StoneBridge"
BRIDGE_HALF = 6.0                 # half its length
BRIDGE_ROAD = 2.4                 # half the road between its parapets
RIVER_MAIN = [
    ([(30, 200), (38, 170)], 3.5),
    ([(38, 170), (56, 140), (78, 110), (94, 82), (100, 60), (100, 50)], 5.5),
    ([(100, 50), (100, 42)], 4.2), ([(100, 42), (100, 26)], 3.0), ([(100, 26), (100, 18)], 4.2),
    ([(100, 18), (101, -4), (100, -22), (100, -24)], 6.0),
    ([(100, -24), (100, -32)], 4.2), ([(100, -32), (100, -48)], 3.0), ([(100, -48), (100, -56)], 4.2),        # (the south bridge)
    ([(100, -56), (93, -68), (72, -74), (40, -70), (10, -66), (0, -66), (-34, -66), (-58, -74), (-68, -92), (-64, -110), (-50, -123), (-44, -133)], 6.0),
]
RIVER_WEST = [
    ([(-96, 190), (-102, 150)], 3.0),
    ([(-102, 150), (-110, 120), (-111, 102), (-111, 100)], 4.5),
    ([(-111, 100), (-111, 92)], 3.8), ([(-111, 92), (-111, 76)], 3.0), ([(-111, 76), (-111, 68)], 3.8),       # (the north bridge)
    ([(-111, 68), (-106, 40), (-100, 10), (-100, 6)], 4.5),
    ([(-100, 6), (-100, -2)], 3.8), ([(-100, -2), (-100, -18)], 3.0), ([(-100, -18), (-100, -26)], 3.8),
    ([(-100, -26), (-94, -48), (-78, -64), (-58, -74)], 4.5),
]
PALISADE = 11.0                   # how far the gorge's rock outcrops reach back from the banks, at most


def bridge_ends(name):
    bx, by = BRIDGES[name]
    return (bx - BRIDGE_HALF, by), (bx + BRIDGE_HALF, by)


# ---- buildings: name -> (mesh, x, y, z, yaw, team). Fronts face -Y at yaw 0, -X (west) at yaw -90, +X (east) at yaw 90.
KIND = {"SM_Dock": "Dock", "SM_Castle": "Castle", "SM_MineCliff": "Gold Mine", "SM_WatchTower": "Watch Tower", "SM_PlazaBanner": "Village Banner",
        "SM_Farmstead_A": "Farm", "SM_Farmstead_B": "Farm", BRIDGE_MESH: "Bridge"}
# Each side starts with its castle, its home mine, a watch tower on the road to its bridge and TWO FARMS (the owner,
# 2026-11-29: no cottages and fenced fields that only look like farms: none, or real ones the side starts with). They
# are the map's own, as its tower is: buildings of the match (Selectable, Name:Farm, Team), not counted in the farm
# limit. Each side's stand either side of its town, 45 to 60 m from its castle; one of each look (A, B) a side. No
# barracks. ONE other mine, neutral: in the knoll at the map's centre (the owner, 2026-11-30: "one gold mine in the
# middle"). Before that the middle had two side by side and each bank a far one under its mountains: FAR_MINES = True
# brings the two far ones back (their crags, meadows and roads with them); each side keeps its home mine either way.
FAR_MINES = False
_SPEC = dict(
    castle0=("SM_Castle", -168.0, -78.0, 0.0, 0),
    mine0=("SM_MineCliff", -96.0, -158.0, -90.0, 0),              # the player's: in the crag over the inlet, facing west
    tower0=("SM_WatchTower", -146.0, -66.0, 0.0, 0),
    farm0a=("SM_Farmstead_A", -134.0, -114.0, -90.0, 0),          # east of the town's road, its gate west to it
    farm0b=("SM_Farmstead_B", -198.0, -106.0, 90.0, 0),           # west of it, its gate east
    castle1=("SM_Castle", 158.0, 120.0, 0.0, 1),
    mine1=("SM_MineCliff", 120.0, 196.0, 0.0, 1),                 # the enemy's: at the foot of the north range, facing south
    tower1=("SM_WatchTower", 132.0, 98.0, 0.0, 1),
    farm1a=("SM_Farmstead_A", 170.0, 147.0, -90.0, 1),            # north of the castle, its gate west to the mine's road
    farm1b=("SM_Farmstead_B", 166.0, 60.0, -90.0, 1),             # south of the town, its gate west to the bridge's road
    mine_c=("SM_MineCliff", 0.0, 24.0, 0.0, "Neutral"),           # the one contested mine: in the knoll at the map's centre, facing south
)
if FAR_MINES:
    _SPEC.update(mine_nw=("SM_MineCliff", -170.0, 156.0, 0.0, "Neutral"),      # the player's bank, far north: under the north-west massif
                 mine_se=("SM_MineCliff", 176.0, -136.0, 180.0, "Neutral"))    # the enemy's bank, far south: under the south-east massif
BUILD = {k: (m, x, y, zb(x, y), yaw, team) for k, (m, x, y, yaw, team) in _SPEC.items()}
NEUTRAL_MINES = tuple(k for k in BUILD if BUILD[k][5] == "Neutral")
HOME_MINES = ("mine0", "mine1")
# the rock a mine is set in: (how far behind the mine its middle lies, radius, seed), and its own hill (crest, reach, seed)
TORS = dict(mine0=(13.0, 13.0, 5), mine1=(12.0, 14.0, 9))
HILLS = dict(mine0=(6.0, (5.0, 8.0), 5), mine1=(6.0, (5.0, 8.0), 9), mine_c=(5.0, (4.0, 7.0), 11))
if FAR_MINES:
    TORS.update(mine_nw=(13.0, 15.0, 3), mine_se=(13.0, 15.0, 7))
    HILLS.update(mine_nw=(6.0, (5.0, 8.0), 3), mine_se=(6.0, (5.0, 8.0), 7))
KNOLL = (0.0, 43.0, 27.0, 14.0)   # the rock the middle's mine is set in: x, y, half sizes


def _bounds(mesh):
    return meta(mesh).get("bounds", [[-5, -5, 0], [5, 5, 5]])


def _front(mesh, x, y, yaw, out=0.0, along=0.0):
    dx, dy = rot(along, _bounds(mesh)[0][1] - out, yaw)
    return (round(x + dx, 3), round(y + dy, 3))


def footprint(key, pad=0.0):
    mesh, x, y, z, yaw = BUILD[key][:5]
    (x0, y0, _), (x1, y1, _) = _bounds(mesh)
    cs = [rot(a, b, yaw) for a in (x0, x1) for b in (y0, y1)]
    return (x + min(c[0] for c in cs) - pad, y + min(c[1] for c in cs) - pad, x + max(c[0] for c in cs) + pad, y + max(c[1] for c in cs) + pad, z)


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


GATE = {}
for _k in BUILD:
    GATE[_k] = front(_k, 1.5 if _k.startswith("mine") else (0.2 if _k.startswith("castle") else 0.3))
G_ = GATE

PLAZA0 = (-168.0, -96.0)
PLAZA1 = (158.0, 102.0)
PLAZA = (PLAZA0, PLAZA1)
SPAWN = (-168.0, -90.0, 45.0)     # x, y, facing (degrees from +X): in front of the player's castle, looking up the valley
START1 = (158.0, 108.0, -135.0)   # (the enemy's)
PLAYER_START = SPAWN
RALLY0 = (-146.0, -84.0)          # where each side's troops gather: by its road to its bridge
RALLY1 = (150.0, 82.0)

# ---- the harbours: the quay (x0, y0, x1, y1) at the cliff's foot, the pier (its land end, its yaw: SM_Dock runs out
# along its own -Y), the stair down from the town (top, foot), the wall on the cliff over the quay with a tower at each
# end, what stands on the quay. The side's troop ship lies off the pier's head.
PORTS = [
    dict(team=0, quay=(-176.0, -204.0, -132.0, -190.0), dock=((-150.0, -204.0), 0.0), stair=((-154.0, -174.5), (-154.0, -190.5)),
         walls=[[(-178.0, -205.0), (-178.0, -188.6), (-158.2, -188.6)], [(-149.8, -188.6), (-130.0, -188.6), (-130.0, -205.0)]],
         things=[("SM_Port_Warehouse", -166.0, -197.5, DOCK_Z, 0.0), ("SM_Port_Crane", -139.0, -200.0, DOCK_Z, -90.0),
                 ("SM_Port_Tower", -179.5, -186.5, LOW_Z, 0.0), ("SM_Port_Tower", -128.5, -186.5, LOW_Z, 0.0)]),
    dict(team=1, quay=(190.0, 62.0, 204.0, 106.0), dock=((204.0, 84.0), 90.0), stair=((174.5, 88.0), (190.5, 88.0)),
         walls=[[(205.0, 60.0), (188.6, 60.0), (188.6, 83.8)], [(188.6, 92.2), (188.6, 108.0), (205.0, 108.0)]],
         things=[("SM_Port_Warehouse", 197.5, 72.0, DOCK_Z, 90.0), ("SM_Port_Crane", 200.0, 99.0, DOCK_Z, 0.0),
                 ("SM_Port_Tower", 186.5, 58.5, LOW_Z, 90.0), ("SM_Port_Tower", 186.5, 109.5, LOW_Z, 90.0)]),
]
WALL_UP = 2.0                     # the harbour walls' height over the town's ground (their merlons half a metre more)
SHIP = "SM_TroopShip"
BERTH = (-16.525, 0.625, 90.0)    # the ship's place from the pier's land end where the pier runs out west (Realm v3's port A), and its yaw
# ---- the old stone landings: a ledge at the cliff's foot (x0, y0, x1, y1) and the stair down to it (top, foot). The
# player's coast has one north of his town, the enemy's north of his: where the other side's ship can land.
STRANDS = [
    dict(name="west", rect=(-236.0, -36.0, -226.0, -2.0), stair=((-205.0, -19.0), (-226.5, -19.0))),
    dict(name="east", rect=(222.0, 152.0, 232.0, 184.0), stair=((201.0, 168.0), (222.5, 168.0))),
]
RAMPS = []                        # (name, from (x, y, z), to (x, y, z), half width, surface, how steep the ground beside it may be)
for _pt in PORTS:
    (_a, _b) = _pt["stair"]
    RAMPS.append(("port%d" % _pt["team"], _a + (zb(*_a),), _b + (DOCK_Z,), 2.5, STONE, 3.0))
for _st in STRANDS:
    (_a, _b) = _st["stair"]
    RAMPS.append(("strand_" + _st["name"], _a + (zb(*_a),), _b + (DOCK_Z,), 2.25, STONE, 3.0))


def dock_local(X, Y, pt):
    """A harbour's pier in its own frame: (across it, along it: 0 at its land end, negative out to sea)."""
    (dx, dy), yaw = pt["dock"]
    a = math.radians(-yaw)
    lx = (X - dx) * math.cos(a) - (Y - dy) * math.sin(a)
    ly = (X - dx) * math.sin(a) + (Y - dy) * math.cos(a)
    return lx, ly


def berth(pt):
    """Where a harbour's troop ship lies: (x, y, yaw)."""
    (dx, dy), yaw = pt["dock"]
    ox, oy = rot(BERTH[0], BERTH[1], yaw + 90.0)
    return (dx + ox, dy + oy, BERTH[2] + yaw + 90.0)


# ---- the contested ground: tagged points of the level (terrain only: nothing captures them)
ZONES = dict(Middle=(0.0, -4.0), WestBridge=BRIDGE_W, EastBridge=BRIDGE_E, NorthBridge=BRIDGE_N, SouthBridge=BRIDGE_S, Ruins=(0.0, -24.0), NorthGlade=(4.0, 86.0))
# the level ground to build on in the middle: (name, x, y, rx, ry)
PADS = [("middle_west", -52.0, -22.0, 22.0, 12.0), ("middle_east", 52.0, -22.0, 22.0, 12.0)]
# (No scenery that looks like a building of the match: the towns had six cottages nobody owned and six fenced fields of
# wheat and greens; the owner had them out, 2026-11-29. What stands in a town is the side's: see _SPEC.)
# ---- the ruins: (mesh, x, y, yaw). A broken ring round an arch south of the middle's mines; an arch and fallen stones in the north glade
RUINS = [("SM_Ruin_Arch", 0.0, -24.0, 0.0), ("SM_Ruin_Pillar_A", -9.0, -21.0, 0.0), ("SM_Ruin_Pillar_B", 9.5, -21.5, 90.0), ("SM_Ruin_Pillar_A", 12.0, -29.0, 0.0),
         ("SM_Ruin_Pillar_C", -12.5, -30.0, 30.0), ("SM_Ruin_Block", -5.0, -34.0, 20.0), ("SM_Ruin_Block", 6.0, -35.0, 100.0), ("SM_Ruin_Pillar_B", -1.0, -37.0, 0.0),
         ("SM_Ruin_Arch", 4.0, 88.0, 20.0), ("SM_Ruin_Pillar_A", -5.0, 84.0, 0.0), ("SM_Ruin_Pillar_C", 12.0, 82.0, 200.0), ("SM_Ruin_Block", 0.0, 78.0, 60.0),
         ("SM_Ruin_Pillar_B", 13.0, 91.0, 0.0), ("SM_Ruin_Block", -9.0, 92.0, 140.0)]


def _roads():
    """The roads: dict(pts, w: half width, surf, clear: half width of the open ground along it). Cobbles in the two
    towns; dirt roads everywhere else, as in the picture."""
    wb, eb, nb, sb = bridge_ends("west"), bridge_ends("east"), bridge_ends("north"), bridge_ends("south")
    s0, s1 = PORTS[0]["stair"][0], PORTS[1]["stair"][0]
    w0, w1 = STRANDS[0]["stair"][0], STRANDS[1]["stair"][0]
    fork0, fork1 = (-128.0, -52.0), (128.0, 66.0)
    r = [
        # ---- the player's town
        dict(pts=[G_["castle0"], PLAZA0], w=1.8, surf=COBBLE, clear=10.0),
        dict(pts=[PLAZA0, (-162.0, -130.0), (-155.0, -160.0), s0], w=1.6, surf=COBBLE, clear=10.0),
        dict(pts=[(-158.0, -147.0), (-132.0, -158.0), G_["mine0"]], w=1.4, surf=DIRT, clear=9.0),
        dict(pts=[PLAZA0, (-150.0, -84.0), fork0], w=2.0, surf=COBBLE, clear=11.0),
        dict(pts=[fork0, (-114.0, -26.0), (-108.0, -10.0), wb[0]], w=2.0, surf=DIRT, clear=11.0),
        dict(pts=[(-150.0, -84.0), (-146.0, -78.0), G_["tower0"]], w=1.2, surf=COBBLE, clear=6.0),
        dict(pts=[G_["farm0a"], (-164.5, -113.0)], w=1.0, surf=DIRT, clear=6.0),          # a track from each farm's gate to the town's road
        dict(pts=[G_["farm0b"], (-166.5, -105.0)], w=1.0, surf=DIRT, clear=6.0),
        # north along the Westwater, through the meadow, to the north bridge; a track down to the old landing
        dict(pts=[fork0, (-142.0, -12.0), (-152.0, 40.0), (-146.0, 66.0), (-130.0, 82.0), nb[0]], w=1.8, surf=DIRT, clear=10.0),
        dict(pts=[(-142.0, -12.0), (-176.0, -18.0), w0], w=1.2, surf=DIRT, clear=7.0),
        # ---- the middle: bridge to bridge, a track to each mine, a track round the knoll to the north glade
        dict(pts=[wb[1], (-86.0, -10.0), (-60.0, -8.0), (-28.0, -5.0), (0.0, -4.0), (30.0, -2.0), (62.0, 12.0), (86.0, 32.0), eb[0]], w=2.0, surf=DIRT, clear=12.0),
        dict(pts=[(0.0, -4.0), G_["mine_c"]], w=1.5, surf=DIRT, clear=9.0),
        dict(pts=[(-60.0, -8.0), (-70.0, 24.0), (-58.0, 58.0), (-28.0, 78.0), (-6.0, 84.0)], w=1.2, surf=DIRT, clear=7.0),
        # from the north bridge down to the glade's track; from the south bridge up to the road through the middle
        dict(pts=[nb[1], (-92.0, 84.0), (-68.0, 74.0), (-58.0, 58.0)], w=1.8, surf=DIRT, clear=10.0),
        dict(pts=[sb[0], (82.0, -38.0), (58.0, -20.0), (30.0, -2.0)], w=1.8, surf=DIRT, clear=10.0),
        # ---- the enemy's town
        dict(pts=[G_["castle1"], PLAZA1], w=1.8, surf=COBBLE, clear=10.0),
        dict(pts=[PLAZA1, (168.0, 94.0), s1], w=1.6, surf=COBBLE, clear=10.0),
        dict(pts=[PLAZA1, (143.0, 112.0), (136.0, 142.0), (126.0, 170.0), G_["mine1"]], w=1.4, surf=DIRT, clear=9.0),
        dict(pts=[PLAZA1, (146.0, 88.0), fork1], w=2.0, surf=COBBLE, clear=11.0),
        dict(pts=[fork1, (114.0, 46.0), (108.0, 34.0), eb[1]], w=2.0, surf=DIRT, clear=11.0),
        dict(pts=[(146.0, 88.0), (140.0, 88.5), G_["tower1"]], w=1.2, surf=COBBLE, clear=6.0),
        dict(pts=[G_["farm1a"], (135.0, 146.0)], w=1.0, surf=DIRT, clear=6.0),            # the farms' tracks: to the mine's road, to the bridge's
        dict(pts=[G_["farm1b"], (146.0, 64.0), (136.0, 75.0)], w=1.0, surf=DIRT, clear=6.0),
        # south down the east bank, through the meadow, to the south bridge; a track to the old landing
        dict(pts=[fork1, (140.0, 20.0), (142.0, -12.0), (126.0, -36.0), sb[1]], w=1.8, surf=DIRT, clear=10.0),
        dict(pts=[PLAZA1, (178.0, 108.0), (188.0, 140.0), (194.0, 162.0), w1], w=1.2, surf=DIRT, clear=7.0),
    ]
    if FAR_MINES:                                                           # the far mines' roads, on from the meadows
        r.append(dict(pts=[(-152.0, 40.0), (-158.0, 92.0), (-166.0, 124.0), G_["mine_nw"]], w=1.4, surf=DIRT, clear=9.0))
        r.append(dict(pts=[(142.0, -12.0), (150.0, -30.0), (160.0, -72.0), (172.0, -104.0), G_["mine_se"]], w=1.4, surf=DIRT, clear=9.0))
    return r


ROADS = _roads()
PATHS = [(r["pts"], r["w"], r["surf"]) for r in ROADS]
APRONS = [G_[k] for k in G_] + [e for b in BRIDGES for e in bridge_ends(b)]
PLAZAS = [PLAZA0, PLAZA1]
# ---- the open ground (everything else on the land is wood or rock): x, y, half sizes, squareness
MEADOWS = [
    (-170.0, -120.0, 56.0, 82.0, 2.6),        # the player's town
    (170.0, 104.0, 58.0, 72.0, 2.6),          # the enemy's
    (0.0, -8.0, 84.0, 44.0, 2.4),             # the middle
    (-114.0, -158.0, 16.0, 16.0, 2.0),        # before the player's home mine
    (120.0, 174.0, 18.0, 18.0, 2.0),          # before the enemy's
    (4.0, 85.0, 22.0, 15.0, 2.0),             # the north glade
    (-148.0, 54.0, 24.0, 30.0, 2.2),          # a meadow on each side's road to its second bridge
    (148.0, -34.0, 24.0, 30.0, 2.2),
]
if FAR_MINES:
    MEADOWS += [(-168.0, 134.0, 26.0, 20.0, 2.2), (176.0, -114.0, 26.0, 20.0, 2.2)]      # before the north-west mine, the south-east one

# The forest: one tree in every FOREST_GRID x FOREST_GRID metres of the wild ground (jittered), FOREST_KEEP of them
# kept in the thickest stands and FOREST_THIN in the thinnest (a slow noise: stands and lighter wood).
FOREST_GRID = 4.0
FOREST_KEEP = 0.94
FOREST_THIN = 0.5
RIDGE_KEEP = 0.4                 # on the mountains' grassy ledges
TREE_GAP = {"A": 12.0, "B": 11.0, "C": 8.0, "D": 4.8}
TREE_CLEAR = {"A": 3.6, "B": 3.4, "C": 2.2, "D": 1.3}
BUILD_MARGIN = 1.5


# ---------------------------------------------------------------------------------------------------- the ground

def grid():
    a = -HALF + (np.arange(N) + 0.5) * CELL
    return np.meshgrid(a, a, indexing="ij")


def box(x0, y0, x1, y1, pad=0.0):
    i0, i1 = max(0, int((x0 - pad + HALF) / CELL)), min(N, int((x1 + pad + HALF) / CELL) + 1)
    j0, j1 = max(0, int((y0 - pad + HALF) / CELL)), min(N, int((y1 + pad + HALF) / CELL) + 1)
    return (slice(i0, i1), slice(j0, j1))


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


def river_dist(X, Y, stretches):
    """Metres from the water's edge (< 0 in the water), only worked out near each stretch (1e9 far from all)."""
    d = np.full(X.shape, 1e9)
    for pts, hw in stretches:
        for a, b in zip(pts[:-1], pts[1:]):
            s = box(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1]), hw + 40.0)
            d[s] = np.minimum(d[s], seg_dist(X[s], Y[s], a, b)[0] - hw)
    return d


def mountains(X, Y):
    """The massifs: (metres over the valley, 0 outside them; metres inside a massif's foot). A tent along each crest
    line, spurs from a ridged sum, and the rock broken into columns and steps as Realm v3's ridges are (no terraces)."""
    xw, yw = warp(X, Y, 9.0, 70.0, 700)
    xw, yw = warp(xw, yw, 3.0, 20.0, 720)
    env = np.zeros(X.shape)
    edge = np.full(X.shape, -1e9)
    for crest in RANGES:
        for (ax, ay, ah, aw), (bx, by, bh, bw) in zip(crest[:-1], crest[1:]):
            s = box(min(ax, bx), min(ay, by), max(ax, bx), max(ay, by), max(aw, bw) + 16.0)
            d, t = seg_dist(xw[s], yw[s], (ax, ay), (bx, by))
            hc, w = ah + (bh - ah) * t, aw + (bw - aw) * t
            env[s] = np.maximum(env[s], hc * np.clip(1.0 - d / w, 0.0, 1.0) ** 1.2)
            edge[s] = np.maximum(edge[s], w - d)
    inside = edge > 0
    foot = np.clip(edge / 5.0, 0.0, 1.0) ** 0.7
    rd = ridged(xw / 1.6, yw, 46.0, 740)
    rd2 = ridged(X, Y, 15.0, 750, 3)
    h = 4.0 * foot + env * (0.55 + 0.6 * rd) + (3.0 * (rd2 - 0.35) + 2.5 * fbm(X, Y, 26.0, 760, 3)) * foot
    h = h + 4.0 * (rd2 - 0.3) * np.clip(env / 30.0, 0.0, 1.0) * foot
    h = h + ((shash(X, Y, 2.0, 796) - 0.5) * 2.4 + (shash(X, Y, 4.5, 797, shear=0.37) - 0.5) * 3.0) * foot
    crag = noise2(X, Y, 30.0, 790, octaves=2)
    q = np.where(crag > 0.66, 2.0, np.where(crag > 0.45, 1.0, 0.5))
    h = np.floor(h / q + shash(X, Y, 3.0, 795)) * q
    h = np.where(inside, np.maximum(h, 3.0), 0.0)
    return np.where(inside, np.round(h * 2.0) / 2.0, 0.0), edge


def clear_field(X, Y):
    """Metres inside the open ground (the meadows and the roads' sides): > 0 where people go."""
    d = np.full(X.shape, -1e9)
    for (cx, cy, rx, ry, p) in MEADOWS:
        s = box(cx - rx, cy - ry, cx + rx, cy + ry, 30.0)
        d[s] = np.maximum(d[s], sup(X[s], Y[s], cx, cy, rx, ry, p))
    for r in ROADS:
        for a, b in zip(r["pts"][:-1], r["pts"][1:]):
            s = box(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1]), r["clear"] + 30.0)
            d[s] = np.maximum(d[s], r["clear"] - seg_dist(X[s], Y[s], a, b)[0])
    return d


def path_fields(X, Y):
    """For every cell: the surface of the road it lies on (-1: none), and how far it is from the nearest road's edge."""
    surf = np.full(X.shape, -1, np.int8)
    best = np.full(X.shape, 1e9, np.float32)
    rag = (noise2(X, Y, 2.2, 5) - 0.5) * 0.7
    for pts, w, sf in PATHS:
        for a, b in zip(pts[:-1], pts[1:]):
            s = box(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1]), w + 9.0)
            d, _t = seg_dist(X[s], Y[s], a, b)
            take = ((d + rag[s]) < w) & (d - w < best[s])
            surf[s] = np.where(take, sf, surf[s])
            best[s] = np.minimum(best[s], d - w)
    for p in PLAZAS:
        s = box(p[0], p[1], p[0], p[1], 6.0)
        plaza = (np.hypot(X[s] - p[0], Y[s] - p[1]) + rag[s]) < 4.2
        surf[s] = np.where(plaza, COBBLE, surf[s])
        best[s] = np.minimum(best[s], np.hypot(X[s] - p[0], Y[s] - p[1]) - 4.2)
    return surf, best


def ramp_fields(X, Y, h):
    """Cuts the stairs into the ground: -> (h, floor mask, surface (-1: none), their cut sides). A stair is a cut with
    stepped rock sides, its floor in quarter-block steps (Realm v3's port stairs)."""
    floor = np.zeros(X.shape, bool)
    sides = np.zeros(X.shape, bool)
    surf = np.full(X.shape, -1, np.int8)
    for (_name, a, b, hw, sf, k) in RAMPS:
        s = box(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1]), hw + 14.0)
        e, t = seg_dist(X[s], Y[s], a, b)
        zr = a[2] + np.round(t * (b[2] - a[2]) / 0.25) * 0.25
        side = np.ceil(np.clip(e - hw, 0.0, None)) * k
        hh = np.clip(h[s], zr - side, zr + side)
        fl = e <= hw
        sides[s] |= ~fl & (hh != h[s])
        h[s] = np.where(fl, zr, hh)
        floor[s] |= fl
        surf[s] = np.where(fl, sf, surf[s])
    return h, floor, surf, sides & ~floor


def bridge_rect(X, Y, name, half_len, half_w):
    bx, by = BRIDGES[name]
    return (np.abs(X - bx) <= half_len) & (np.abs(Y - by) <= half_w)


def heights():
    X, Y = grid()
    n1, n2, n3 = noise2(X, Y, 14.0, 3), noise2(X, Y, 7.0, 17), noise2(X, Y, 26.0, 131)
    R = {}
    B = base_field(X, Y)

    # ---- the stairs' floors, the quays and the landings (where the plan is exact)
    rfloor0 = np.zeros(X.shape, bool)
    for (_n, a, b, hw, _s, _k) in RAMPS:
        rfloor0 |= seg_dist(X, Y, a, b)[0] <= hw
    quay = np.zeros(X.shape, bool)
    strand = np.zeros(X.shape, bool)
    for pt in PORTS:
        quay |= in_rect(X, Y, pt["quay"])
    for st in STRANDS:
        strand |= in_rect(X, Y, st["rect"])
    stage = quay | strand

    # ---- the coast: where the land ends (dc: metres inside it); the islets
    crag = (noise2(X, Y, 6.0, 11) - 0.5) * 3.0 + (noise2(X, Y, 24.0, 12) - 0.5) * 6.0
    for q in [pt["quay"] for pt in PORTS] + [st["rect"] for st in STRANDS]:
        crag = crag * np.clip((rect_dist(X, Y, q) - 5.0) / 12.0, 0.0, 1.0)
    crag = crag * np.clip((np.hypot(X - FALLS[0], Y - FALLS[1]) - 9.0) / 10.0, 0.0, 1.0)
    dc = sdist(X, Y, COAST) + crag
    isle = np.full(X.shape, -1e9)
    for (ix, iy, r) in ISLETS:
        isle = np.maximum(isle, sup(X, Y, ix, iy, r, r, 3.2) + crag * 0.25)
    dc = np.maximum(dc, isle)
    dc = np.where(stage | rfloor0, np.maximum(dc, 3.0), dc)
    land = dc > 0

    # ---- the streams
    near_bridge = np.full(X.shape, 1e9)
    for (bx, by) in BRIDGES.values():
        near_bridge = np.minimum(near_bridge, np.hypot(X - bx, Y - by))
    calm_r = np.clip((near_bridge - 13.0) / 6.0, 0.0, 1.0)                  # the banks are straight at the bridges, ragged elsewhere
    d_riv = river_dist(X, Y, RIVER_MAIN + RIVER_WEST) + (noise2(X, Y, 3.0, 21) - 0.5) * 0.9 * calm_r
    water = (d_riv < 0) & land
    corridor = np.zeros(X.shape, bool)
    for name in BRIDGES:
        corridor |= bridge_rect(X, Y, name, BRIDGE_HALF + 0.75, BRIDGE_ROAD)

    # ---- the open ground and the wood's floor
    clear = clear_field(X, Y) + (n3 - 0.5) * 9.0 + (n2 - 0.5) * 3.0
    fine = noise2(X, Y, 5.0, 903)
    hq = np.floor((B + (fine - 0.5) * 0.18) / 0.25 + 0.5) * 0.25               # level where B is; quarter-block shelves that wander where it rises
    roll = np.clip((noise2(X, Y, 64.0, 901, octaves=2) - 0.3) / 0.45, 0.0, 1.0) ** 1.2
    amp = np.clip((-clear - 1.0) / 14.0, 0.0, 1.0)
    hf = np.round((B + 2.5 * roll * amp + (fine - 0.5) * 0.3) / 0.5) * 0.5
    h = np.where(clear > 0, hq, hf)

    # ---- the mountains
    mt, medge = mountains(X, Y)
    mountain = (mt > 0) & land
    h = np.where(mountain, np.round(B * 2.0) / 2.0 + mt, h)
    R["mountain"] = mountain

    # ---- the rock the mines are set in: the knoll in the middle, a crag behind each of the others
    tor = np.zeros(X.shape, bool)
    kx, ky, krx, kry = KNOLL
    s = box(kx - krx, ky - kry, kx + krx, ky + kry, 12.0)
    up = np.clip(sup(X[s], Y[s], kx, ky, krx, kry, 2.2) + (n2[s] - 0.5) * 3.0 + (n1[s] - 0.5) * 2.0, 0.0, None)
    tq = 1.0 + np.floor(shash(X[s], Y[s], 2.5, 431) * 2.6)
    th = up / 1.3 + np.clip(up - 7.0, 0.0, None) * 0.8
    h[s] = np.where(up > 0, np.maximum(h[s], MID_Z + np.clip(np.ceil(th / tq) * tq, 1.0, 9.0)), h[s])
    tor[s] |= up > 0
    for key, (back, tr, seed) in TORS.items():
        bx_, by_ = rot(0.0, _bounds(BUILD[key][0])[1][1] + back - 5.5, BUILD[key][4])
        tx, ty = BUILD[key][1] + bx_, BUILD[key][2] + by_
        s = box(tx - tr, ty - tr, tx + tr, ty + tr, 14.0)
        x, y = X[s], Y[s]
        base = BUILD[key][3]
        ang = np.arctan2(y - ty, x - tx)
        dt = np.hypot(x - tx, y - ty) - (n2[s] - 0.5) * 3.0 + 1.8 * np.sin(ang * 2 + 0.7 + seed) + 1.2 * np.sin(ang * 3 + 2.1) + 0.8 * np.sin(ang * 5 + 4.0)
        m = dt < tr
        up = np.clip(tr - dt, 0.0, None)
        tq = 1.0 + np.floor(shash(x, y, 2.5, 430 + seed) * 2.6)
        th = up / 1.5 + np.clip(up - 8.0, 0.0, None) * 0.9
        h[s] = np.where(m, np.maximum(h[s], base + np.clip(np.ceil(th / tq) * tq, 1.0, 9.0)), h[s])
        tor[s] |= m
    for key, (crest, reach, hseed) in HILLS.items():
        s = box(BUILD[key][1], BUILD[key][2], BUILD[key][1], BUILD[key][2], 30.0)
        x, y = X[s], Y[s]
        mh = minehill.hill(x, y, BUILD[key][1], BUILD[key][2], BUILD[key][4], crest, reach, hseed, noise2(x, y, 7.0, 400 + hseed))
        h[s] = np.where(mh > 0, np.maximum(h[s], BUILD[key][3] + mh), h[s])
        tor[s] |= mh > 0

    # ---- the gorge: rock outcrops along the banks in broken stretches (not at the bridges, not where people go),
    # highest over the water, stepping down away from it
    deep = PALISADE * np.clip((noise2(X, Y, 30.0, 301) - 0.40) / 0.16, 0.0, 1.0) * np.clip((near_bridge - 26.0) / 10.0, 0.0, 1.0) * np.clip(-clear / 4.0, 0.0, 1.0)
    pal = (d_riv > 1.0) & (d_riv - 1.0 < deep - 1.0) & land & ~mountain & (dc > 8.0)
    h = np.where(pal, np.maximum(h, MID_Z + 1.0 + np.round(np.clip((deep - (d_riv - 1.0)) * 0.42 + (noise2(X, Y, 7.0, 303) - 0.5) * 2.0, 0.0, 4.5) * 2.0) / 2.0), h)
    R["pal"] = pal
    tor |= pal

    # ---- the stairs down to the quays and the landings
    h, rfloor, rsurf, rsides = ramp_fields(X, Y, h)
    R["rside"] = rsides & ~stage
    h = np.where(stage & ~rfloor, DOCK_Z, h)

    # ---- the rock the mines are set in, the buildings' pads
    for k in BUILD:
        if BUILD[k][0] == "SM_MineCliff":
            h = np.where(behind(k, X, Y), np.maximum(h, BUILD[k][3] + 5.0), h)
    pads = [footprint(k, 1.0) for k in BUILD]
    for k, (x0, y0, x1, y1, z) in zip(BUILD, pads):
        if BUILD[k][0] == "SM_MineCliff":
            h, _bay = minehill.embed(X, Y, h, BUILD[k][1], BUILD[k][2], BUILD[k][3], BUILD[k][4])
        else:
            h = np.where(in_rect(X, Y, (x0, y0, x1, y1)), z, h)
    yards = []                                                              # (level ground kept free that is no building's: none now)
    # (the bridges' ends stand on level ground)
    for name in BRIDGES:
        h = np.where(bridge_rect(X, Y, name, BRIDGE_HALF + 4.0, 4.0) & ~water & (d_riv > 0.4), MID_Z, h)

    # ---- the harbours' walls: stone, a metre thick, on the cliff over the quay; merlons along their top
    wall = np.zeros(X.shape, bool)
    for pt in PORTS:
        for line in pt["walls"]:
            run = 0.0
            for a, b in zip(line[:-1], line[1:]):
                s = box(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1]), 2.0)
                d, t = seg_dist(X[s], Y[s], a, b)
                L = math.hypot(b[0] - a[0], b[1] - a[1])
                m = (d <= 0.55) & (dc[s] > 0.6) & ~quay[s] & ~rfloor[s]
                merlon = (np.floor((run + t * L) / 0.75) % 2 == 0) & (d > 0.2)
                h[s] = np.where(m, LOW_Z + WALL_UP + np.where(merlon, 0.5, 0.0), h[s])
                wall[s] |= m
                run += L
    R["wall"] = wall

    # ---- the streams' beds and banks: the water lies 2.5 m under the valley's ground, between rock
    h = np.where(water, RIVER - 0.75, h)
    h = np.where(water & (d_riv < -0.9), RIVER - 1.25, h)
    blk = shash(X, Y, 1.5, 7, shear=0.4)
    blk2 = shash(X, Y, 0.75, 9)
    bank = (d_riv >= 0) & (d_riv < 2.0) & land & ~corridor
    shelf = bank & (d_riv < 0.75) & (blk > 0.55) & (near_bridge > 9.0)
    h = np.where(shelf, np.minimum(h, RIVER + 1.0 + np.round(blk2 * 2.0) * 0.5), h)
    R["bank"] = bank

    # ---- the sea: ragged rock ledges on the cliff's edge, rocks standing in the water at its foot, the bed
    keep_c = rfloor | dilate(stage, 8) | wall | (np.hypot(X - FALLS[0], Y - FALLS[1]) < 10.0)
    for k in BUILD:
        keep_c |= in_rect(X, Y, footprint(k, 1.5)[:4])
    cut1 = land & (dc < 1.3) & (blk > 0.62) & ~keep_c
    cut2 = land & (dc < 2.6) & (dc >= 1.3) & (blk > 0.8) & ~keep_c
    h = np.where(cut1, h - 1.0 - np.round(blk2 * 3.0) * 0.5, h)
    h = np.where(cut2, h - 0.5 - np.round(blk2) * 0.5, h)
    h = np.where(~land, SEABED, h)
    rocks = ~land & (dc > -3.2) & (blk > 0.52) & ~dilate(stage, 24) & (np.hypot(X - FALLS[0], Y - FALLS[1]) > 14.0)
    h = np.where(rocks, SEA - 0.5 + np.round(blk2 * 5.0) * 0.5 * (1.0 + dc / 3.2), h)
    sea = ~land
    R["cut"] = (cut1 | cut2 | shelf) & ~water
    deck = np.zeros(X.shape, bool)
    for pt in PORTS:                                                        # the piers' planks (SM_Dock: 3 m wide, 9 m long, a head 8 x 3.5 m)
        lx, ly = dock_local(X, Y, pt)
        deck |= ((np.abs(lx) <= 1.5) & (ly <= 0.25) & (ly >= -9.0)) | ((np.abs(lx) <= 4.0) & (ly <= -9.0) & (ly >= -12.5))

    # ---- what is what
    roads, road_d = path_fields(X, Y)
    path = (roads >= 0) | rfloor
    steep = (h - min_near(h, 2)) >= 0.75
    # where people go: the open ground, less the rock, the gorge and the cliffs' edges; the stairs, the quays, the piers
    region = (clear > 0) & land & ~mountain & ~tor & (dc > 3.0) & (d_riv > 2.5)
    for k in BUILD:
        region |= in_rect(X, Y, footprint(k, 0.5)[:4])
    region |= stage | rfloor
    region &= ~(R["rside"] & ~rfloor)
    region &= land
    region |= deck | corridor
    wild = (land & ~region) | sea
    open_ = region & ~path & ~steep & ~stage & ~deck & ~corridor

    # ---- where nobody may go (the hidden walls stand on its edge): everything outside that region (the wood, the
    # rock, the gorge, the sea) and the rim of every drop inside it. Not the roads, the stairs, the bridges, the piers.
    rimdrop = (h - min_near(h, 4) > 1.5) & region & ~path & ~stage & ~deck & ~corridor
    hazard = (~region) | rimdrop
    hazard &= ~rfloor & ~corridor & ~deck
    R.update(n1=n1, n2=n2, tor=tor, flank=np.zeros(X.shape, bool), middle=region & (sup(X, Y, *MEADOWS[2]) > -6.0))
    return dict(X=X, Y=Y, h=h, B=B, land=land, dc=dc, sea=sea & ~rocks, rocks=rocks, deck=deck, quay=quay, strand=strand, stage=stage, wet=water, water=water,
                d_riv=d_riv, wz=np.where(water, RIVER, np.nan).astype(np.float32), path=path, roads=roads, road_d=road_d, rfloor=rfloor, rsurf=rsurf, pads=pads,
                yards=yards, hazard=hazard, corridor=corridor, R=R, wild=wild, open=open_, region=region, rim=rimdrop, steep=steep, clear=clear, top=h,
                medge=medge)


def surface(G):
    X, Y, h, R = G["X"], G["Y"], G["h"], G["R"]
    s = np.zeros(X.shape, np.int8)
    hs = shash(X, Y, 0.5, 13)
    drop = h - min_near(h, 2)
    rise = max_near(h, 2) - h
    mtn, wild, tor = R["mountain"], G["wild"], R["tor"]
    # the wood's floor: grass, earth and moss in patches
    forest = wild & ~mtn & ~tor & G["land"]
    s[forest & (noise2(X, Y, 5.0, 41) > 0.7)] = DIRT
    s[forest & (noise2(X, Y, 3.0, 61) > 0.78)] = MOSSY
    # the mountains: rock; grass on the low ledges; snow on what is level enough, high up
    up = h - G["B"]
    ledge = mtn & (drop < 0.75) & (up < 9.0 + (noise2(X, Y, 22.0, 97) - 0.5) * 10.0) & (noise2(X, Y, 9.0, 98) > 0.35)
    rock = mtn & ~ledge
    high = np.clip((up - 6.0) / 22.0, 0.0, 1.0)
    s[rock] = np.where(hs[rock] > 0.55 - 0.32 * high[rock], STONE, MOSSY)
    line = SNOW_LINE + (noise2(X, Y, 18.0, 99) - 0.5) * 14.0
    snow = mtn & (up > line) & ((drop < 1.25) | (up > line + 5.0))
    s[snow] = SNOW
    # the crags, the knoll and the gorge's outcrops
    s[tor] = np.where(hs[tor] > 0.45, STONE, MOSSY)
    s[tor & (drop < 0.5) & (rise < 0.5) & (hs > 0.5) & ~G["region"]] = GRASS
    edge = G["region"] & ~wild & (drop >= 2.0) & (hs > 0.5)              # the rim of a cliff: moss among the grass
    s[edge] = MOSSY
    # where people go: grass, a little earth and moss
    tame = G["region"] & ~wild
    s[tame & (noise2(X, Y, 5.0, 43) > 0.84)] = DIRT
    s[tame & (noise2(X, Y, 3.0, 63) > 0.86)] = MOSSY
    rd = G["roads"] >= 0
    s[rd & ~wild] = G["roads"][rd & ~wild]
    side = R["rside"]
    s[side] = np.where(hs[side] > 0.5, STONE, MOSSY)
    s[G["stage"]] = np.where(hs[G["stage"]] > 0.3, COBBLE, STONE)
    rs = G["rsurf"] >= 0
    s[rs] = G["rsurf"][rs]
    s[R["wall"]] = STONE
    # the gorge: rock banks, a gravel bed; the coast's ledges and rocks; the seabed
    bank = R["bank"] & ~G["corridor"]
    s[bank] = np.where(hs[bank] > 0.4, STONE, MOSSY)
    cut = R["cut"]
    s[cut] = np.where(hs[cut] > 0.5, STONE, MOSSY)
    s[G["rocks"]] = np.where(hs[G["rocks"]] > 0.6, MOSSY, STONE)
    s[G["sea"]] = GRAVEL
    s[G["water"]] = GRAVEL
    s[(rise >= 2.0) & (s == GRASS) & wild & (hs > 0.5)] = MOSSY          # the foot of a cliff
    return s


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
        it = self.add(mesh, x, y, yaw, z=z, group=group, team=team, tags=tags)
        for pr in meta(mesh).get("props", []):
            px, py = rot(pr["pos"][0], pr["pos"][1], yaw)
            self.add(pr["mesh"], x + px, y + py, yaw + float(pr.get("yaw", 0.0)), float(pr.get("scale", 1.0)), z=z + pr["pos"][2], group="props")
        return it

    def tree(self, kind, x, y, yaw=0.0, scale=1.0, group="forest", z=None):
        r = {"A": 1.6, "B": 1.5, "C": 1.1, "D": 0.7}[kind] * scale
        self.add("SM_Tree2_%s_Trunk" % kind, x, y, yaw, scale, z=z, dz=-0.15, group=group, r=r)
        self.add("SM_Tree2_%s_Leaves" % kind, x, y, yaw, scale, z=z, dz=-0.15, group=group)
        self.trees.append((x, y, kind, scale))

    def fence(self, rect, z, gap=None):
        """A rail fence round a rectangle, 2 m pieces; gap = (side 'n'|'s'|'e'|'w', from, to): an opening between two
        posts (town_layout's)."""
        x0, y0, x1, y1 = rect
        sides = dict(s=((x0, y0), (x1, y0)), e=((x1, y0), (x1, y1)), n=((x1, y1), (x0, y1)), w=((x0, y1), (x0, y0)))
        for name, ((ax, ay), (bx, by)) in sides.items():
            L = math.hypot(bx - ax, by - ay)
            runs = [(0.0, L)]
            if gap and gap[0] == name:
                horiz = name in "sn"
                g0, g1 = sorted((abs(gap[1] - (ax if horiz else ay)), abs(gap[2] - (ax if horiz else ay))))
                runs = [(0.0, g0), (g1, L)]
                for g in (g0, g1):
                    t = g / L
                    self.add("SM_Fence_Post", ax + (bx - ax) * t, ay + (by - ay) * t, 0.0, z=z, group="farm", r=0.3)
            yaw = math.degrees(math.atan2(by - ay, bx - ax))
            for (r0, r1) in runs:
                if r1 - r0 < 0.4:
                    continue
                k = max(1, int(round((r1 - r0) / 2.0)))
                sc = (r1 - r0) / (k * 2.0)
                for j in range(k):
                    t = (r0 + (r1 - r0) * j / float(k)) / L
                    it = self.add("SM_Fence_Straight", ax + (bx - ax) * t, ay + (by - ay) * t, yaw, z=z, group="farm")
                    it["scale3"] = [round(sc, 3), 1.0, 1.0]
            self.add("SM_Fence_Post", ax, ay, yaw, z=z, group="farm", r=0.3)


def rect_gap(x, y, f):
    return math.hypot(max(f[0] - x, 0.0, x - f[2]), max(f[1] - y, 0.0, y - f[3]))


_FOOT_ = {k: footprint(k) for k in BUILD}


def tree_blocked(x, y, kind, scale=1.0, margin=BUILD_MARGIN):
    """Would this tree stand in or right against a building (its footprint and its gate)? The rule the game's
    AVLForest::ClearTrees applies when a building is put down, applied to the plan."""
    reach = TREE_CLEAR[kind] * scale + margin
    for k in BUILD:
        if rect_gap(x, y, _FOOT_[k]) < reach:
            return k
    for k, (gx, gy) in GATE.items():
        if math.hypot(x - gx, y - gy) < reach + 3.0:
            return k + " gate"
    return None


def forest_spots(G, s):
    """The wood and the mountains' few trees: [(x, y, z, kind, scale)]. One candidate in every FOREST_GRID metres,
    jittered; kept where the ground is wild land, not rock, level enough for a trunk, and far enough from where people
    go that the crown does not hang over it (2.5 m for the small tree, 5 m for the middle one, 8 m for the giants);
    thinned by a slow noise into thick stands and lighter wood."""
    X, Y, h, R = G["X"], G["Y"], G["h"], G["R"]
    mtn = R["mountain"]
    wood = G["wild"] & G["land"] & ~R["tor"] & ~R["cut"] & ~R["wall"] & (G["dc"] > 2.6) & ~G["path"] & ~G["water"] & (G["d_riv"] > 1.5) & ~dilate(G["stage"], 12)
    wood &= np.where(mtn, s == GRASS, np.isin(s, (GRASS, DIRT, MOSSY)))
    near = [~dilate(G["region"], k) for k in (10, 20, 32)]
    k = int(round(FOREST_GRID / CELL))
    nb = N // k
    I, J = np.meshgrid(np.arange(nb), np.arange(nb), indexing="ij")
    out = []
    for attempt in range(3):                                                # (a candidate on a shelf's edge: try again nearby)
        ci = (I * k + 1 + (hash2(I, J, 301 + 7 * attempt) * (k - 2)).astype(int)).ravel()
        cj = (J * k + 1 + (hash2(I, J, 303 + 7 * attempt) * (k - 2)).astype(int)).ravel()
        cell_id = (I * nb + J).ravel()
        keep = wood[ci, cj] & near[0][ci, cj]
        ci, cj, cell_id = ci[keep], cj[keep], cell_id[keep]
        r = int(round(0.5 / CELL))
        lo = np.full(len(ci), 1e9)
        hi = np.full(len(ci), -1e9)
        for di in range(-r, r + 1):
            for dj in range(-r, r + 1):
                v = h[np.clip(ci + di, 0, N - 1), np.clip(cj + dj, 0, N - 1)]
                lo, hi = np.minimum(lo, v), np.maximum(hi, v)
        flat = (hi - lo) <= 0.51
        out.append((ci[flat], cj[flat], lo[flat], cell_id[flat]))
    seen = set()
    spots = []
    for (ci, cj, lo, cid) in out:
        x, y = X[ci, cj], Y[ci, cj]
        m = mtn[ci, cj]
        r0 = hash2(ci, cj, 305)
        r1 = hash2(ci, cj, 307)
        r2 = hash2(ci, cj, 309)
        dense = np.clip((noise2(x, y, 44.0, 311) - 0.28) / 0.4, 0.0, 1.0)
        n5, n8 = near[1][ci, cj], near[2][ci, cj]
        for q in range(len(ci)):
            if int(cid[q]) in seen:
                continue
            seen.add(int(cid[q]))
            if r0[q] > (RIDGE_KEEP if m[q] else FOREST_THIN + (FOREST_KEEP - FOREST_THIN) * dense[q]):
                continue
            kind = "D"
            if not m[q]:
                if r1[q] < 0.008 and n8[q]:
                    kind = "A" if r1[q] < 0.004 else "B"
                elif r1[q] < 0.07 and n5[q]:
                    kind = "C"
            spots.append((float(x[q]), float(y[q]), float(max(lo[q], h[ci[q], cj[q]] - 0.3)), kind, float(0.85 + r2[q] * 0.35)))
    return spots


def things(G, s):
    X, Y, h, R = G["X"], G["Y"], G["h"], G["R"]
    sc = Scene(G, s)
    rng = np.random.default_rng(20261129)
    wild = G["wild"]

    # ---- the buildings (with what their sidecars ask to have placed with them), the bridges, the banners
    for key, (mesh, x, y, z, yaw, team) in BUILD.items():
        sc.building(mesh, x, y, z - 0.01, yaw, team, tags=(["Mounded"] if mesh == "SM_MineCliff" else None))
    for name, (bx, by) in BRIDGES.items():
        sc.add(BRIDGE_MESH, bx, by, 90.0, z=MID_Z + 0.04, group="buildings", team="Neutral")
    for pt in PORTS:                                                      # the harbours: the pier and its ship, what stands on the quay
        (dx, dy), dyaw = pt["dock"]
        sc.building("SM_Dock", dx, dy, DOCK_Z, dyaw, pt["team"])
        bx, by, byaw = berth(pt)
        ship = sc.add(SHIP, bx, by, byaw, z=SEA, group="props", tags=["TroopShip:%d" % pt["team"]])
        ship["cloth"] = pt["team"]
        for (mesh, x, y, z, yaw) in pt["things"]:
            sc.add(mesh, x, y, yaw, z=z, group="port", r=3.0, team=pt["team"])
    sc.add("SM_PlazaBanner", PLAZA0[0], PLAZA0[1], z=zb(*PLAZA0), r=1.3, team=0)
    sc.add("SM_PlazaBanner", PLAZA1[0], PLAZA1[1], yaw=180.0, z=zb(*PLAZA1), r=1.3, team=1)
    # a purple banner beside every neutral mine's mouth (the concept's)
    for k in NEUTRAL_MINES:
        x, y = front(k, 2.0, -5.5)
        sc.add("SM_NeutralBanner", x, y, BUILD[k][4], group="props", r=0.6)
    for (mesh, x, y, yaw) in RUINS:
        sc.add(mesh, x, y, yaw, group="ruins", r=1.4)

    # (the farms are buildings, above: each farmstead's wheat is its own, placed with it from its sidecar; the towns
    # have no cottages and no fields that are nobody's)
    clutter = []
    for t in "01":
        clutter += [("SM_FlowerPlanter", front("castle" + t, 1.0, -3.6), 0), ("SM_FlowerPlanter", front("castle" + t, 1.0, 3.6), 0),
                    ("SM_MineCart", front("mine" + t, 1.0, 3.0), BUILD["mine" + t][4]), ("SM_Barrel", front("mine" + t, 0.6, -3.0), 0),
                    ("SM_Crate", front("mine" + t, 1.2, -4.0), 30)]
    for k in NEUTRAL_MINES:
        clutter += [("SM_MineCart", front(k, 1.0, 3.2), BUILD[k][4]), ("SM_Crate", front(k, 0.8, -3.4), 30), ("SM_Barrel", front(k, 0.6, -4.4), 0)]
    for name in BRIDGES:
        (ax, ay), (bx, by) = bridge_ends(name)
        clutter += [("SM_Signpost", (ax - 4.0, ay + 4.6), 200), ("SM_Signpost", (bx + 4.0, by - 4.6), 20)]
    for (mesh, (x, y), yaw) in clutter:
        sc.add(mesh, x, y, yaw, r=0.9)

    def cell(x, y):
        return int(np.clip((x + HALF) / CELL, 2, N - 3)), int(np.clip((y + HALF) / CELL, 2, N - 3))

    def level(x, y, r=2):
        i, j = cell(x, y)
        i0, i1, j0, j1 = max(i - r, 0), min(i + r, N - 1), max(j - r, 0), min(j + r, N - 1)
        v = (h[i0, j], h[i, j], h[i1, j], h[i, j0], h[i, j1])
        return max(v) - min(v) <= 0.0

    rects = [p[:4] for p in G["pads"]] + [y[:4] for y in G["yards"]]

    def on_pad(x, y, pad=0.6):
        for (x0, y0, x1, y1) in rects:
            if x0 - pad < x < x1 + pad and y0 - pad < y < y1 + pad:
                return True
        if any(math.hypot(x - bx, y - by) < 12.0 for (bx, by) in BRIDGES.values()):
            return True
        return math.hypot(x - PLAZA0[0], y - PLAZA0[1]) < 5.5 or math.hypot(x - PLAZA1[0], y - PLAZA1[1]) < 5.5

    path_d = G["road_d"]

    def free(x, y, r, path_gap=0.5, allow_pad=False):
        i, j = cell(x, y)
        if s[i, j] in (COBBLE, PLANK, GRAVEL, STONE) or G["hazard"][i, j] or not G["land"][i, j] or wild[i, j] or G["stage"][i, j] or G["rfloor"][i, j]:
            return False
        if path_d[i, j] < path_gap + r or not level(x, y, max(1, int(r / CELL))):
            return False
        if not allow_pad and on_pad(x, y, 0.4 + r):
            return False
        return not sc.solid.hits(x, y, r)

    # ---- lantern posts along the cobbled roads, alternating sides; at the plazas, the bridges' ends and the stairs' heads
    for pts, w, surf in PATHS:
        if surf != COBBLE:
            continue
        run, side = 12.0, 1
        for a, b in zip(pts[:-1], pts[1:]):
            L = math.hypot(b[0] - a[0], b[1] - a[1])
            ux, uy = (b[0] - a[0]) / max(L, 1e-6), (b[1] - a[1]) / max(L, 1e-6)
            d = 0.0
            while d < L:
                if run >= 26.0:
                    x, y = a[0] + ux * d - uy * side * (w + 1.0), a[1] + uy * d + ux * side * (w + 1.0)
                    if free(x, y, 0.45, 0.25):
                        sc.add("SM_LanternPost", x, y, r=1.0)
                        run, side = 0.0, -side
                d += 0.5
                run += 0.5
    for p in PLAZAS:
        for (dx, dy) in ((-4.6, 2.6), (4.4, -3.0), (3.2, 4.0), (-3.4, -4.4)):
            x, y = p[0] + dx, p[1] + dy
            if free(x, y, 0.4, 0.2, allow_pad=True):
                sc.add("SM_LanternPost_Tall", x, y, yaw=math.degrees(math.atan2(p[1] - y, p[0] - x)) + 90.0, r=1.0)
    for name in BRIDGES:
        for k, (bx, by) in enumerate(bridge_ends(name)):
            x, y = bx + (-2.0 if k == 0 else 2.0), by + 4.2
            if free(x, y, 0.4, 0.2, allow_pad=True):
                sc.add("SM_LanternPost", x, y, r=1.0)

    # ---- the wood (and the mountains' few trees): where nobody goes. Instances of the level's AVLForest
    count = dict(A=0, B=0, C=0, D=0)
    sc.wild_trees = 0
    if "--no-trees" not in sys.argv:
        for (x, y, z, kind, scale) in forest_spots(G, s):
            if tree_blocked(x, y, kind, scale):
                continue
            sc.tree(kind, x, y, float(rng.integers(0, 4)) * 90.0, scale, "wild", z)
            count[kind] += 1
            sc.wild_trees += 1

    # ---- a few trees where people go: along the edges of the open ground, none by a road, none in or against a building
    near_trees = []
    edge_zone = (G["clear"] > 1.0) & (G["clear"] < 9.0) & G["region"]

    def lone(n, kinds):
        got, tries = 0, 0
        while got < n and tries < 60000:
            tries += 1
            x, y = rng.uniform(-HALF + 5, HALF - 5, 2)
            i, j = cell(x, y)
            if not edge_zone[i, j]:
                continue
            kind = str(rng.choice(kinds))
            rad = {"A": 1.6, "B": 1.5, "C": 1.1, "D": 0.7}[kind]
            scale = float(rng.uniform(0.85, 1.1))
            if not free(x, y, rad + 0.6, 3.0) or tree_blocked(x, y, kind, scale) or any(math.hypot(x - ax, y - ay) < 9.0 for (ax, ay) in APRONS):
                continue
            if any(math.hypot(x - a, y - b) < 7.0 for (a, b) in near_trees):
                continue
            sc.tree(kind, x, y, float(rng.integers(0, 4)) * 90.0, scale, "forest")
            near_trees.append((x, y))
            count[kind] += 1
            got += 1

    lone(70, ["D", "D", "D", "C"])
    sc.cleared = 0

    # ---- undergrowth and rocks where people go
    def scatter(n, meshes, r, group, gap, scale=(0.9, 1.15), where=None, solid=False):
        placed, t = [], 0
        while len(placed) < n and t < n * 200:
            t += 1
            x, y = rng.uniform(-HALF + 3, HALF - 3, 2)
            i, j = cell(x, y)
            if where is not None and not where[i, j]:
                continue
            if not free(x, y, r, 0.3) or any(math.hypot(x - a, y - b) < gap for a, b in placed[-300:]):
                continue
            placed.append((x, y))
            yaw = float(rng.uniform(0, 360)) if group != "rocks" else float(rng.integers(0, 4)) * 90.0
            sc.add(str(rng.choice(meshes)), x, y, yaw, float(rng.uniform(*scale)), group=group, r=r if solid else None)

    scatter(46, ["SM_Rock_A", "SM_Rock_B", "SM_Rock_B", "SM_Rock_C", "SM_Rock_C", "SM_Rock_D", "SM_Rock_E"], 1.5, "rocks", 6.0, scale=(0.7, 1.0), solid=True, where=edge_zone)
    scatter(320, ["SM_Bush_A", "SM_Bush_A", "SM_Bush_B", "SM_Bush_B", "SM_Bush_C"], 0.8, "plants", 2.2, scale=(0.8, 1.25), where=edge_zone)
    scatter(1700, ["SM_Flowers_A", "SM_Flowers_B", "SM_Flowers_C", "SM_Flowers_D"], 0.3, "plants", 1.0)
    scatter(3800, ["SM_GrassTuft_A", "SM_GrassTuft_B", "SM_GrassTuft_C", "SM_GrassTuft_C"], 0.3, "plants", 0.6, scale=(0.9, 1.5))

    # ---- bushes along the wood's edge, where it shows
    edge_band = dilate(G["region"], 28) & ~dilate(G["region"], 6) & wild & G["land"] & ~R["mountain"] & ~R["tor"] & (s == GRASS) & (G["d_riv"] > 2.0)
    k = 0
    for _ in range(80000):
        if k >= 520:
            break
        x, y = rng.uniform(-HALF + 3, HALF - 3, 2)
        i, j = cell(x, y)
        if edge_band[i, j] and level(x, y, 3) and not sc.solid.hits(x, y, 0.8, 1.0):
            sc.add(str(rng.choice(["SM_Bush_A", "SM_Bush_B", "SM_Bush_C"])), x, y, float(rng.uniform(0, 360)), float(rng.uniform(0.9, 1.4)), group="plants")
            k += 1
    sc.tree_counts = dict(count)
    return sc


# ---------------------------------------------------------------------------------------------------- balance

def walk_map(G):
    """The ground on 50 cm cells, as the game's path grid sees it (without trees): where a unit can stand, and its
    height there."""
    hz = G["hazard"]
    H = hz[0::2, 0::2] | hz[1::2, 0::2] | hz[0::2, 1::2] | hz[1::2, 1::2]
    X, Y = G["X"][0::2, 0::2] + CELL / 2, G["Y"][0::2, 0::2] + CELL / 2
    blocked = H.copy()
    for k in BUILD:
        blocked |= in_rect(X, Y, footprint(k, 0.25)[:4])
    hh = np.maximum(np.maximum(G["h"][0::2, 0::2], G["h"][1::2, 0::2]), np.maximum(G["h"][0::2, 1::2], G["h"][1::2, 1::2]))
    dk = G["deck"][0::2, 0::2] | G["deck"][1::2, 1::2]                        # the piers' planks
    hh = np.where(dk, DOCK_Z, hh)
    co = G["corridor"][0::2, 0::2] & G["corridor"][1::2, 1::2]                # the bridges' decks
    hh = np.where(co, MID_Z, hh)
    return ~blocked, hh, X, Y


def balance(G, verbose=False):
    """Walking distances (metres, shortest routes over the ground) from each side's castle door, the ground each side
    has to build on, and the proof that the bridges are the only way by land: with a bridge shut, no route joins the
    two castles. None without scipy."""
    try:
        from scipy.sparse import coo_matrix
        from scipy.sparse.csgraph import dijkstra
    except Exception:
        return None
    ok, hh, X, Y = walk_map(G)
    n = ok.shape[0]
    idx = np.arange(n * n).reshape(n, n)

    def graph(ok):
        rows, cols, wts = [], [], []

        def link(di, dj, w, extra=None):
            a = (slice(max(0, -di), n - max(0, di)), slice(max(0, -dj), n - max(0, dj)))
            b = (slice(max(0, di), n - max(0, -di)), slice(max(0, dj), n - max(0, -dj)))
            m = ok[a] & ok[b] & (np.abs(hh[a] - hh[b]) <= 0.5)
            if extra is not None:
                m &= extra[a]
            rows.append(idx[a][m]); cols.append(idx[b][m]); wts.append(np.full(int(m.sum()), w))
            return m

        step = {}
        for (di, dj) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            m = np.zeros((n, n), bool)
            a = (slice(max(0, -di), n - max(0, di)), slice(max(0, -dj), n - max(0, dj)))
            m[a] = link(di, dj, 0.5)
            step[(di, dj)] = m
        for (di, dj) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
            link(di, dj, 0.5 * math.sqrt(2.0), step[(di, 0)] & step[(0, dj)])
        return coo_matrix((np.concatenate(wts), (np.concatenate(rows), np.concatenate(cols))), shape=(n * n, n * n)).tocsr()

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
        q = pt["quay"]
        pts["quay" + t] = ((q[0] + q[2]) / 2.0, (q[1] + q[3]) / 2.0)
    for st in STRANDS:
        r = st["rect"]
        pts["landing_" + st["name"]] = ((r[0] + r[2]) / 2.0, (r[1] + r[3]) / 2.0)
    pts.update(middle=ZONES["Middle"], glade=ZONES["NorthGlade"], bridge0=(bridge_ends("west")[0][0] - 1.0, BRIDGE_W[1]), bridge1=(bridge_ends("east")[1][0] + 1.0, BRIDGE_E[1]),
               second0=(bridge_ends("north")[0][0] - 1.0, BRIDGE_N[1]), second1=(bridge_ends("south")[1][0] + 1.0, BRIDGE_S[1]))
    for (name, x, y, _rx, _ry) in PADS:
        pts[name] = (x, y)
    nodes = {k: node(v) for k, v in pts.items()}
    D = dijkstra(graph(ok), directed=False, indices=[nodes["castle0"], nodes["castle1"]])

    def d(t, k):
        if nodes[k] is None:
            return None
        v = float(D[t, nodes[k]])
        return None if not math.isfinite(v) else round(v, 1)

    def side(t):
        s, o = str(t), str(1 - t)
        far = dict(far_mine=d(t, "mine_nw" if t == 0 else "mine_se")) if FAR_MINES else {}
        return dict(home_mine=d(t, "mine" + s), tower=d(t, "tower" + s), farm_a=d(t, "farm" + s + "a"), farm_b=d(t, "farm" + s + "b"), quay=d(t, "quay" + s), **far,
                    own_landing=d(t, "landing_west" if t == 0 else "landing_east"), own_bridge=d(t, "bridge" + s), own_second_bridge=d(t, "second" + s),
                    middle=d(t, "middle"), centre_mine=d(t, "mine_c"), north_glade=d(t, "glade"),
                    enemy_bridge=d(t, "bridge" + o), enemy_second_bridge=d(t, "second" + o), enemy_castle=d(t, "castle" + o), enemy_quay=d(t, "quay" + o))

    rep = dict(player=side(0), enemy=side(1), heights=dict(towns=LOW_Z, valley=MID_Z, river=RIVER, sea=SEA, summit=float(G["h"].max())),
               note="metres walked from the castle's door by the shortest route over the ground (50 cm cells, steps of at most 50 cm, "
                    "no hazard, no building; trees not counted)")
    def castle_to_castle(down):
        ok2 = ok.copy()
        for name in down:
            bx, by = BRIDGES[name]
            ok2 &= ~((np.abs(X - bx) < BRIDGE_HALF + 2.0) & (np.abs(Y - by) < 8.0))
        v = float(dijkstra(graph(ok2), directed=False, indices=[nodes["castle0"]])[0, nodes["castle1"]])
        return None if not math.isfinite(v) else round(v, 1)

    shut = {name: castle_to_castle([name]) for name in BRIDGES}
    rep["with_a_bridge_shut"] = dict(shut, note="the route from the player's castle to the enemy's with that one bridge down (each stream has a second: the way round)")
    both = {stream: castle_to_castle(names) for stream, names in STREAM_BRIDGES.items()}
    rep["with_a_streams_bridges_shut"] = dict(both, note="the same with both bridges of one stream down: None = there is no route (the bridges are the only ways by land)")

    d0, d1 = D[0].reshape(n, n), D[1].reshape(n, n)
    taken = G["path"][0::2, 0::2] | G["path"][1::2, 1::2]
    for k in BUILD:
        taken |= in_rect(X, Y, footprint(k, 2.0)[:4])
    flat = np.ones((n, n), bool)
    for (di, dj) in ((3, 0), (-3, 0), (0, 3), (0, -3)):
        flat &= np.roll(np.roll(hh, di, 0), dj, 1) == hh
    reach = ok & np.isfinite(d0) & ~taken & flat
    mid = G["R"]["middle"][0::2, 0::2]
    area = dict(walkable_total=int((ok & np.isfinite(d0)).sum() * 0.25), buildable_total=int(reach.sum() * 0.25),
                middle=dict(buildable=int((reach & mid).sum() * 0.25)),
                player_bank=dict(buildable=int((reach & ~mid & (d0 < d1)).sum() * 0.25)), enemy_bank=dict(buildable=int((reach & ~mid & (d1 < d0)).sum() * 0.25)))
    rep["ground_m2"] = dict(area, note="square metres. buildable: level ground (over 1.5 m) that can be walked to, less roads and buildings (and 2 m "
                                       "round them); walkable_total: all the ground a unit can reach")
    rep["unreachable"] = sorted(k for k in pts if nodes[k] is None or not math.isfinite(float(D[0, nodes[k]])))
    if verbose:
        print("%-24s %8s %8s" % ("from the castle door to", "player", "enemy"))
        for k in rep["player"]:
            print("%-24s %8s %8s" % (k, rep["player"][k], rep["enemy"][k]))
        print("with a bridge shut: %s" % shut)
        print("with both bridges of a stream shut: %s" % both)
        for k, v in area.items():
            print("%-24s %s" % (k, v))
        print("unreachable: %s" % (rep["unreachable"] or "none"))
    return rep


def hard_edges(G):
    """The owner's terrain rule, measured: cells of open ground (not wild, hazard, a road or a stair) with a drop of a
    metre or more to a neighbour that is open ground too."""
    h = G["h"]
    openg = ~(G["wild"] | G["hazard"] | G["path"] | G["stage"] | G["corridor"])
    for k in BUILD:                                                         # (a mine's own rock, a building's pad)
        openg &= ~in_rect(G["X"], G["Y"], footprint(k, 1.5)[:4])
    bad = np.zeros(h.shape, bool)
    for ax in (0, 1):
        for sh in (1, -1):
            bad |= openg & np.roll(openg, sh, axis=ax) & (h - np.roll(h, sh, axis=ax) >= 1.0)
    G["hard"] = bad
    return int(bad.sum())


# ---------------------------------------------------------------------------------------------------- output

def ue(p):
    """Layout metres (+Y north) -> Unreal centimetres (+Y south)."""
    return [round(p[0] * 100.0, 1), round(-p[1] * 100.0, 1), round(p[2] * 100.0, 1)]


def teams(G):
    h = G["h"]

    def entry(key):
        mesh, x, y, z, yaw, team = BUILD[key]
        f = footprint(key)
        e = dict(key=key, kind=KIND[mesh], mesh=mesh, team=team, pos=[x, y, z], yaw=yaw, footprint=[round(v, 3) for v in f[:4]],
                 pos_ue=ue((x, y, z)), yaw_ue=-yaw)
        gx, gy = GATE[key]
        e["gate"] = [gx, gy, round(ground(h, gx, gy), 3)]
        e["gate_ue"] = ue(e["gate"])
        return e

    def point(p, z=None):
        q = [p[0], p[1], round(ground(h, p[0], p[1]) if z is None else z, 3)]
        return dict(pos=q, pos_ue=ue(q))

    out = {}
    wb, eb = bridge_ends("west"), bridge_ends("east")
    for team, plaza, start, rally, bridge in ((0, PLAZA0, SPAWN, RALLY0, (wb[0][0] - 2.0, wb[0][1])), (1, PLAZA1, START1, RALLY1, (eb[1][0] + 2.0, eb[1][1]))):
        b = [entry(k) for k in BUILD if BUILD[k][5] == team]
        (dx, dy), _yaw = PORTS[team]["dock"]
        out[str(team)] = dict(name="player" if team == 0 else "enemy", castle=next(e for e in b if e["kind"] == "Castle"),
                              buildings=b, start=dict(point(start), yaw=start[2], yaw_ue=-start[2]), rally=point(rally), plaza=point(plaza),
                              bridge_end=point(bridge), dock=point((dx, dy), DOCK_Z))
    out["neutral"] = dict(buildings=[entry(k) for k in BUILD if BUILD[k][5] == "Neutral"])
    out["axes"] = "pos: metres, +X east, +Y north, +Z up, yaw counter-clockwise from above (fronts face -Y at yaw 0). " \
                  "pos_ue / yaw_ue: Unreal centimetres (x, -y, z) and degrees (-yaw)."
    out["tags"] = "every building actor: Selectable, Name:<kind>, Team:0|1|Neutral. Markers (TargetPoint actors): TeamStart:0, TeamStart:1, " \
                  "Rally:0, Rally:1, and the contested ground Middle, WestBridge, EastBridge, NorthBridge, SouthBridge, Ruins, NorthGlade."
    return out


def buildable_areas():
    """The named level grounds, for whoever places buildings."""
    out = [dict(name="town%d" % t, team=t, z=LOW_Z, centre=[cx, cy], radii=[rx, ry], kind="build") for t, (cx, cy, rx, ry) in enumerate(LOWS)]
    out += [dict(name=n, team="Neutral", z=MID_Z, centre=[x, y], radii=[rx, ry], kind="build") for (n, x, y, rx, ry) in PADS]
    return out


def _sky():
    """Clouds (x, y, z, half sizes) and flocks of birds (x, y, z, the loop's radius): puffs over the mountains, banks
    beyond the edges, flocks over the middle, the towns and the massifs."""
    clouds = []
    for k, (x, y, z) in enumerate(((-200.0, 190.0, 96.0), (-120.0, 232.0, 84.0), (10.0, 236.0, 92.0), (120.0, 240.0, 78.0), (-240.0, 100.0, 80.0),
                                   (214.0, -180.0, 94.0), (140.0, -220.0, 86.0), (40.0, -224.0, 80.0), (236.0, -110.0, 78.0))):
        clouds.append((x, y, z, 9.0 + 3.0 * (k % 3), 7.0 + 2.0 * (k % 2), 4.5))
    for k in range(10):                                                     # banks beyond the edges
        a = 2 * math.pi * (k + 0.5) / 10
        r = 340.0 + 30.0 * (k % 5) / 4.0
        clouds.append((round(r * math.cos(a), 1), round(r * math.sin(a), 1), 60.0 + 7.0 * (k % 5), 26.0, 18.0, 8.0))
    flocks = [(0.0, 0.0, 60.0, 70.0), (-165.0, -110.0, 56.0, 70.0), (170.0, 110.0, 56.0, 70.0), (-190.0, 190.0, 100.0, 70.0), (200.0, -180.0, 98.0, 70.0)]
    return dict(clouds=clouds, flocks=flocks, birds_per_flock=6)


def build(write=True, verbose=False):
    G = heights()
    s = surface(G)
    sc = things(G, s)
    h = G["h"]
    tm = teams(G)
    markers = []
    for t in ("0", "1"):
        markers.append(dict(tag="TeamStart:" + t, pos=tm[t]["start"]["pos"], yaw=tm[t]["start"]["yaw"]))
        markers.append(dict(tag="Rally:" + t, pos=tm[t]["rally"]["pos"], yaw=tm[t]["start"]["yaw"]))
    for tag, (zx, zy) in ZONES.items():
        markers.append(dict(tag=tag, pos=[zx, zy, MID_Z if tag.endswith("Bridge") else round(ground(h, zx, zy), 3)], yaw=0.0))
    bal = balance(G, verbose)
    edges = hard_edges(G)
    counts = {}
    for it in sc.items:
        counts[it["mesh"]] = counts.get(it["mesh"], 0) + 1
    land_m2 = float(G["land"].sum()) * CELL * CELL
    wood_m2 = float((G["wild"] & G["land"] & ~G["R"]["mountain"] & ~G["R"]["tor"] & ~G["water"]).sum()) * CELL * CELL
    layout = dict(
        name=TITLE, map=MAP,
        camera=dict(pos=list(C.POS), target=list(C.TARGET), hfov=C.HFOV, az=C.AZ, el=C.EL, width=C.W, height=C.H),
        terrain=dict(cell=CELL, half=HALF, zmin=ZMIN, top=TOP, sea=SEA, seabed=SEABED, water=WAT, river=RIVER, surfaces=SURF, hard_edge_cells=edges,
                     land_m2=round(land_m2), forest_m2=round(wood_m2), mountain_m2=round(float(G["R"]["mountain"].sum()) * CELL * CELL),
                     region_m2=round(float((G["region"] & G["land"]).sum()) * CELL * CELL)),
        spawn=dict(pos=[PLAYER_START[0], PLAYER_START[1], ground(h, PLAYER_START[0], PLAYER_START[1])], yaw=PLAYER_START[2]),
        places=dict(plaza=PLAZA0, plaza1=PLAZA1, glade=ZONES["NorthGlade"], middle=ZONES["Middle"], falls=FALLS,
                    ports=[dict(team=pt["team"], quay=pt["quay"], dock=pt["dock"][0], yaw=pt["dock"][1], berth=berth(pt)) for pt in PORTS],
                    landings=[dict(name=st["name"], rect=st["rect"]) for st in STRANDS],
                    bridges={k: dict(centre=v, west_end=bridge_ends(k)[0], east_end=bridge_ends(k)[1]) for k, v in BRIDGES.items()},
                    stairs={r[0]: dict(head=r[1], foot=r[2], half_width=r[3]) for r in RAMPS},
                    **{k: (v[1], v[2]) for k, v in BUILD.items()}),
        gates=GATE,
        teams=tm,
        markers=markers,
        balance=bal,
        buildable=buildable_areas(),
        sky=_sky(),
        trees=dict(count=sc.tree_counts, clear=TREE_CLEAR, margin=BUILD_MARGIN, cleared_at_build=sc.cleared, wild=sc.wild_trees,
                   per_hectare_of_forest=round(sc.wild_trees / max(wood_m2, 1.0) * 1e4),
                   faces=int(sum(sc.tree_counts[k] * (meta("SM_Tree2_%s_Trunk" % k).get("faces", 0) + meta("SM_Tree2_%s_Leaves" % k).get("faces", 0)) for k in "ABCD"))),
        instances=sc.items,
    )
    if write:
        os.makedirs(OUT, exist_ok=True)
        if bal is None and os.path.exists(os.path.join(OUT, NAME + ".json")):     # no scipy: keep the measured routes
            try:
                layout["balance"] = json.load(open(os.path.join(OUT, NAME + ".json"))).get("balance")
            except Exception:
                pass
        with open(os.path.join(OUT, NAME + ".json"), "w") as f:
            json.dump(layout, f)
        np.savez_compressed(os.path.join(OUT, NAME + "_terrain.npz"), h=G["top"].astype(np.float32), s=s, hazard=G["hazard"], wz=G["wz"],
                            voxels=G["h"].astype(np.float32), land=G["land"], sea=G["sea"], water=G["water"], dc=np.clip(G["dc"], -40.0, 40.0).astype(np.float16))
    faces = sum(meta(m).get("faces", 0) * n for m, n in counts.items())
    print("stonebridgevale: %d instances, %d kinds, %.2f M faces; trees %s (%d of them in the wood: %d per hectare of it) = %.2f M faces; "
          "land %.0f m2: wood %.0f, mountains %.0f, where people go %.0f; summit %.0f m; hard edges on open ground: %d cells; no sidecar: %s" % (
              len(sc.items), len(counts), faces / 1e6, sc.tree_counts, sc.wild_trees, layout["trees"]["per_hectare_of_forest"], layout["trees"]["faces"] / 1e6,
              land_m2, wood_m2, layout["terrain"]["mountain_m2"], layout["terrain"]["region_m2"], float(G["h"].max()), edges, ", ".join(sorted(sc.missing)) or "none"))
    return layout, G, s


def load():
    """The plan as it was last written (for the terrain script in Blender: no need to work it all out again):
    -> (layout, G, s) with the fields the meshers use."""
    layout = json.load(open(os.path.join(OUT, NAME + ".json")))
    z = np.load(os.path.join(OUT, NAME + "_terrain.npz"))
    X, Y = grid()
    G = dict(X=X, Y=Y, h=z["voxels"].astype(np.float64), land=z["land"], sea=z["sea"], water=z["water"], hazard=z["hazard"], dc=z["dc"].astype(np.float32))
    return layout, G, z["s"]


def debug(layout, G, s, path=None):
    """The plan from above (north up), 2 px per metre: surfaces, heights, hazard edge, buildings, trees."""
    from PIL import Image, ImageDraw
    h = G["h"]
    cols = np.array([(96, 150, 50), (190, 160, 110), (140, 100, 60), (120, 120, 120), (150, 150, 150), (110, 140, 100), (200, 140, 70), (240, 244, 250)], np.uint8)
    shade = 0.62 + 0.02 * np.clip(h, -3, 14) + 0.004 * np.clip(h - 14, 0, 100)
    shade = shade + np.clip((np.roll(h, 2, 0) - np.roll(h, -2, 0)) * -0.05 + (np.roll(h, 2, 1) - np.roll(h, -2, 1)) * 0.05, -0.25, 0.25)
    rgb = cols[s].astype(np.float32) * shade[:, :, None]
    rgb[G["region"] & (s == 0)] *= 1.18
    rgb[G["sea"]] = (40, 90, 160)
    rgb[G["water"]] = (70, 140, 200)
    hz = G["hazard"]
    edge = hz & ~(np.roll(hz, 1, 0) & np.roll(hz, -1, 0) & np.roll(hz, 1, 1) & np.roll(hz, -1, 1))
    rgb[edge] = (255, 40, 40)
    if "hard" in G:
        rgb[dilate(G["hard"], 2)] = (255, 0, 255)
    img = np.clip(rgb, 0, 255).astype(np.uint8).transpose(1, 0, 2)[::-1]
    K = CELL * 2
    im = Image.fromarray(img[::2, ::2])
    dr = ImageDraw.Draw(im)

    def px(x, y):
        return ((x + HALF) / K, (HALF - y) / K)

    if "--no-trees" not in sys.argv:
        for it in layout["instances"]:
            x, y, _z = it["pos"]
            if it["mesh"].endswith("_Leaves"):
                kind = it["mesh"].split("_")[-2]
                r = {"A": 6.5, "B": 6.5, "C": 4.2, "D": 2.4}.get(kind, 2) * it.get("scale", 1.0) / K
                c = px(x, y)
                g = {"A": (22, 78, 30), "B": (26, 84, 34), "C": (34, 98, 38), "D": (44, 112, 44)}[kind]
                dr.ellipse([c[0] - r, c[1] - r, c[0] + r, c[1] + r], fill=g, outline=(18, 60, 22))
    for k, v in BUILD.items():
        f = footprint(k)
        a, b = px(f[0], f[3]), px(f[2], f[1])
        dr.rectangle([a[0], a[1], b[0], b[1]], outline=(80, 160, 255) if v[5] == 0 else ((255, 80, 80) if v[5] == 1 else (255, 255, 255)), width=3)
        g = px(*GATE[k])
        dr.ellipse([g[0] - 4, g[1] - 4, g[0] + 4, g[1] + 4], fill=(255, 0, 255))
        dr.text((a[0] + 4, a[1] + 4), k, fill=(255, 255, 255))
    for name, (bx, by) in BRIDGES.items():
        a, b = px(bx - BRIDGE_HALF, by + 3.0), px(bx + BRIDGE_HALF, by - 3.0)
        dr.rectangle([a[0], a[1], b[0], b[1]], outline=(255, 255, 0), width=2)
    for it in layout["instances"]:
        if it.get("group") in ("port", "ruins") or it["mesh"] == SHIP:
            c = px(it["pos"][0], it["pos"][1])
            dr.rectangle([c[0] - 5, c[1] - 5, c[0] + 5, c[1] + 5], outline=(255, 200, 0), width=2)
    path = path or os.path.join(ROOT, "Saved", NAME + "_plan.png")
    im.save(path)
    print(path)


if __name__ == "__main__":
    L, G_all, S = build(verbose="--balance" in sys.argv or "--debug" in sys.argv)
    if "--debug" in sys.argv:
        debug(L, G_all, S)
