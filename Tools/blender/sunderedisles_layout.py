"""The Sundered Isles: the naval battle map (L_SunderedIsles), after the owner's concept (Saved/AgentRefs: two tall
cliff-edged isles that curve round a central sea, a round island with a stone circle between them). Pure numpy
(+ scipy for the route check, when it is there); writes SourceArt/sunderedisles.json and
SourceArt/sunderedisles_terrain.npz (heights, surfaces, the hazard map).

    Blender -b --factory-startup --python Tools/blender/sunderedisles_layout.py        (or: import sunderedisles_layout as R; R.build())
    Tools/.venv/Scripts/python Tools/blender/sunderedisles_layout.py [--debug] [--check]   (--debug: Saved/sunderedisles_plan.png,
                                                                                        the plan from above; --check: the routes)

Written from realmv3_layout.py (the same conventions: world metres, +X east, +Y north, +Z up; the postcard camera,
sunderedisles_cam.py, looks from the south, as the concept does). Everything in it is seeded.

  the isles     two organic landmasses, the player's in the west and the enemy's in the east, each some 190 m wide and
                390 m long, curving round the central sea like two brackets: a headland in the north-east that reaches
                toward the middle, a bay facing the island, a lobe in the south-east that shelters the harbour. Jagged
                sea cliffs all round. The northern part of each is its plateau (14 m: the castle, the home gold mine in
                the foot of the snowy peak in the outer north corner, two watch towers, two farms), and south of it the
                land steps down in wooded terraces between cliffs: ONE road winds down them in three legs with two
                hairpins (torches, banners and a fence along it) to the harbour on the south shore: a stone quay, a
                warehouse, a crane, the harbour tower, the pier and the side's troop ship. On the bluff east of the
                harbour a stream runs to the cliff's edge and falls into the harbour's bay
  the island    in the middle, round and low (2.5 m over the sea: the game's shore maker, UVLShore, lays the beach
                round it and steps the land down to it), all of it ground to walk and build on: an ancient stone
                circle in its middle and ONE contested gold mine in a crag south of it, on the island's middle line,
                under purple banners (the owner, 2026-11-30: one mine in the middle; there were two, either side)
  the sea       everything else: deep water with rocky islets. There is no way between the three lands but by troop
                ship: from a harbour to the island's beach, or to the other harbour
FAIR, NOT MIRRORED (the owner's call, 2026-11-29: "organic, asymmetric landmasses"). What the game is played on is the
same for both sides, (x, y) of the player's being (-x, y) of the enemy's: the castles, mines, towers and farms, the
plateaus' south rims, the roads down, the harbours, the streams, the island. What is not: the two coasts (each drawn on
its own), the peaks, the cliffs, the terraces' edges, the forest, the rocks, the islets, and every noise the ground is
made from. So the walking distances are equal (--check prints them) and the plateaus' tops differ by a few per cent.
"""
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import sunderedisles_cam as C
import minehill
import softground
import town_layout as T
from town_layout import seg_dist, dist_polyline, in_poly, in_rect, meta, rot

ROOT = T.ROOT
OUT = T.OUT
MESHES = T.MESHES
NAME = "sunderedisles"
TITLE = "Sundered Isles"
LEVEL = "/Game/Maps/L_SunderedIsles"

CELL = 0.25
HALF = 288.0                      # the ground's grid is 576 m square (the map's edge, open sea, lies further out)
N = int(2 * HALF / CELL)
ZMIN = -10.0
TOP = 120.0
WAT = -6.0                        # the sea
SEA = WAT
SEABED = -8.0
PLATEAU_Z = 14.0                  # the two bases: 20 m over the sea
ISLE_Z = SEA + 2.5                # the island in the middle: low enough for the shore maker to terrace it whole wherever the water is (UVLShore::LowRim)
DOCK_Z = SEA + 1.0                # the harbours' quays and piers
FOOT_Z = SEA + 2.0                # the lowest ledge of a sea cliff
LOW_Z = 1.5                       # the lowest of the hillsides' terraces (the roads' last legs run down to the quays in a cutting)
BLUFF_Z = 6.5                     # the bluffs east of the harbours, where the streams run: 12.5 m over the sea

SURF = T.SURF + ["snow"]
GRASS, COBBLE, DIRT, GRAVEL, STONE, MOSSY, PLANK, SNOW = range(8)


# ---------------------------------------------------------------------------------------------------- noise
# (read at the true (x, y): nothing natural is the same on the two sides of the map)

def hash2(ix, iy, seed=0):
    return T.hash2(np.asarray(ix), np.asarray(iy), seed)


def noise2(X, Y, scale, seed=0, octaves=3):
    return T.noise2(np.asarray(X, np.float64), np.asarray(Y, np.float64), scale, seed, octaves)


def shash(X, Y, size, seed, shear=0.0):
    """A random number 0 .. 1 per block of `size` metres (the rows pushed along by `shear` blocks each)."""
    x, y = np.asarray(X, np.float64), np.asarray(Y, np.float64)
    j = np.floor(y / size)
    return T.hash2(np.floor((x + shear * size * j) / size), j, seed)


def ridged(X, Y, scale, seed, octaves=4, gain=0.5):
    """A ridged sum, 0 .. 1 (sharp crests, smooth feet): see realmv2_layout.ridged."""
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


# ---------------------------------------------------------------------------------------------------- the plan

def mx(p):
    """The enemy's twin of a point of the player's side."""
    return (-p[0],) + tuple(p[1:])


def _oval(x, y, rx, ry, n=56, p=2.2):
    out = []
    for k in range(n):
        a = 2 * math.pi * k / n
        c, s = math.cos(a), math.sin(a)
        r = 1.0 / ((abs(c) / rx) ** p + (abs(s) / ry) ** p) ** (1.0 / p)
        out.append((round(x + r * c, 2), round(y + r * s, 2)))
    return out


def _curve(pts, n=4):
    """A smooth line through the points (Catmull-Rom, n pieces to a span; it starts and ends at the first and the last)."""
    p = [pts[0]] + list(pts) + [pts[-1]]
    out = []
    for k in range(1, len(p) - 2):
        a, b, c, d = p[k - 1], p[k], p[k + 1], p[k + 2]
        for q in range(n):
            t = q / float(n)
            t2, t3 = t * t, t * t * t
            out.append(tuple(round(0.5 * (2.0 * b[i] + (c[i] - a[i]) * t + (2.0 * a[i] - 5.0 * b[i] + 4.0 * c[i] - d[i]) * t2
                                          + (3.0 * b[i] - a[i] - 3.0 * c[i] + d[i]) * t3), 2) for i in (0, 1)))
    out.append(tuple(pts[-1]))
    return out


# ---- the harbours: one per side on its south shore. The coast is straight there (PORT_Y); the quay lies at its foot.
PORT_XC = -216.0                  # the middle of the west harbour
PORT_Y = -126.0
QUAY0 = (PORT_XC - 28.0, PORT_Y - 14.0, PORT_XC + 24.0, PORT_Y)
DOCK0 = (PORT_XC + 10.0, PORT_Y - 14.0)        # the pier's land end; it runs out south (SM_Dock at yaw 0)
_PORT_W, _PORT_E = QUAY0[0] - 8.0, QUAY0[2] + 8.0      # the straight coast behind the quay

# ---- the coasts: each isle's own, drawn from the inner end of its harbour round the isle to the outer end (the
# south-east lobe and the stream's cliff, the bay that faces the island, the north-east headland, the north coast,
# the peak's corner, the outer coast). The two harbours and what the roads need are each other's mirror; the rest is not.
_W = [(_PORT_E, PORT_Y), (-172.0, -140.0), (-158.0, -160.0), (-132.0, -173.0), (-103.0, -162.0), (-88.0, -134.0), (-97.0, -100.0),
      (-116.0, -64.0), (-136.0, -32.0), (-144.0, 0.0), (-138.0, 28.0), (-122.0, 58.0), (-102.0, 92.0), (-84.0, 126.0), (-68.0, 160.0), (-66.0, 192.0),
      (-88.0, 213.0), (-124.0, 207.0), (-160.0, 219.0), (-200.0, 216.0), (-240.0, 222.0), (-264.0, 196.0), (-272.0, 152.0),
      (-266.0, 112.0), (-272.0, 74.0), (-265.0, 34.0), (-270.0, -8.0), (-263.0, -50.0), (-267.0, -92.0), (-258.0, -118.0), (_PORT_W, PORT_Y)]
_E = [(-_PORT_E, PORT_Y), (172.0, -140.0), (161.0, -158.0), (144.0, -176.0), (114.0, -170.0), (94.0, -146.0), (99.0, -108.0),
      (117.0, -70.0), (131.0, -40.0), (146.0, -8.0), (142.0, 26.0), (128.0, 54.0), (106.0, 82.0), (93.0, 116.0), (76.0, 148.0), (58.0, 178.0),
      (66.0, 208.0), (100.0, 200.0), (134.0, 214.0), (172.0, 206.0), (212.0, 222.0), (250.0, 212.0), (268.0, 184.0), (263.0, 146.0),
      (272.0, 108.0), (268.0, 64.0), (261.0, 26.0), (268.0, -16.0), (271.0, -58.0), (263.0, -96.0), (260.0, -119.0), (-_PORT_W, PORT_Y)]
COAST0 = _curve(_W)
COAST1 = _curve(_E)
COASTS = (COAST0, COAST1)

# ---- the plateaus: north of this line (the same on both sides: the south rim, through the road's head)
_HEAD = (-176.0, 34.0)
PLAT0 = [(-320.0, 30.0), (-240.0, 31.0), (-204.0, 32.0), (_HEAD[0], _HEAD[1] - 1.0), (-152.0, 30.0), (-132.0, 24.0), (-40.0, 22.0), (-40.0, 320.0), (-320.0, 320.0)]
PLAT1 = [mx(p) for p in PLAT0][::-1]

# ---- the snowy peaks, in each isle's outer north corner: (x, y, radius, height over the plateau, seed). The first of
# each side is the one the home mine is set in; the others are its shoulders (each isle's own)
PEAK0 = (-236.0, 178.0, 46.0, 38.0, 0)
PEAKS = [PEAK0, (-190.0, 202.0, 20.0, 13.0, 3), (236.0, 176.0, 44.0, 35.0, 1), (254.0, 132.0, 24.0, 15.0, 4), (206.0, 206.0, 17.0, 10.0, 6)]
SNOW_UP = 17.0                    # snow from this high over the plateau

# ---- the island in the middle: an oval 144 x 124 m; the stone circle; the one contested mine
ISLE = _oval(0.0, 0.0, 72.0, 62.0)
HENGE = (0.0, 14.0)
HENGE_R = 11.0
# the islets (x, y, half size): rocks in the sea, clear of the ships' ways (harbour to harbour along the south, each
# harbour to its side of the island); the small ones are stacks off the cliffs
ISLETS = [(-30.0, 204.0, 9.0), (42.0, 170.0, 6.0), (4.0, 118.0, 7.5), (-64.0, -230.0, 9.5), (30.0, -242.0, 7.0), (40.0, -128.0, 5.0),
          (-12.0, -256.0, 4.0), (-20.0, 152.0, 3.5), (-268.0, -152.0, 3.5), (118.0, 228.0, 3.0), (52.0, 232.0, 4.5), (-2.0, 250.0, 5.0),
          (-150.0, 238.0, 3.5), (274.0, -146.0, 3.0)]

# ---- the one road of each isle, from the plateau's south rim down the terraces to the quay: (name, from (x, y, z),
# to (x, y, z), half width, surface, how steep the ground beside it may be: metres up or down per metre away). Three
# legs (1 in 12 to 1 in 16) and two level hairpins. As Realm v3's base ramps it is SMOOTH: the voxel ground rises in
# quarter-block shelves, which read as a stair, so the road and its shoulders are covered by a sloping sheet
# (SM_SunderedIslesRamps: the ground's own top faces on the true slope; assets/sunderedisles_terrain.py build_sheet).
ROAD_HW = 6.0
_L1A, _L1B = (-236.0, -6.0), (-236.0, -18.0)
_L2A, _L2B = (-150.0, -58.0), (-150.0, -70.0)
_FOOT = (PORT_XC + 2.0, PORT_Y - 2.0)
RAMPS = [
    ("road0a", _HEAD + (PLATEAU_Z,), _L1A + (8.0,), ROAD_HW, DIRT, 0.5),
    ("turn0a", _L1A + (8.0,), _L1B + (8.0,), ROAD_HW, DIRT, 0.5),
    ("road0b", _L1B + (8.0,), _L2A + (2.0,), ROAD_HW, DIRT, 0.5),
    ("turn0b", _L2A + (2.0,), _L2B + (2.0,), ROAD_HW, DIRT, 0.5),
    ("road0c", _L2B + (2.0,), _FOOT + (DOCK_Z,), ROAD_HW, DIRT, 0.5),
]
RAMPS += [(n.replace("0", "1"), mx(a), mx(b), hw, sf, k) for (n, a, b, hw, sf, k) in RAMPS]

# ---- the hillsides' terraces. South of the plateau the ground takes the height of the NEAREST piece of the road
# (so each leg runs along a terrace of its own, level across and falling with it) and of these few places besides
# (x, y, z): where two of them meet, a cliff. The shelf under the plateau's rim east of the road's head, and the
# bluff east of the harbour that the stream runs over.
SHELF0 = [(-138.0, 0.0, 8.0), (-128.0, -30.0, 8.0),
          (-152.0, -114.0, BLUFF_Z), (-126.0, -104.0, BLUFF_Z), (-120.0, -136.0, BLUFF_Z), (-142.0, -150.0, BLUFF_Z), (-166.0, -131.0, BLUFF_Z)]
RIM_HOLD = 10.0                   # the plateau holds its height this far less than a road's terrace would (the cliff under its rim stands near it)

# ---- the streams: from a spring's pool on the bluff to the cliff's edge beside the harbour, and over it into the
# bay (the west one's bed; the fall is at its end, where the coast is)
STREAM0 = [(-125.0, -103.0), (-138.0, -110.0), (-152.0, -122.0), (-163.0, -131.0), (-171.0, -138.5)]
STREAM_HW = (1.5, 2.5)            # half its width: at the spring, at the lip
POOL_R = 3.6


def _port(sg, team):
    """A harbour (sg -1: the west one, +1: the east one): the quay, the pier, the ship's berth, what stands on the quay."""
    xc = sg * -PORT_XC
    q = (min(sg * -QUAY0[0], sg * -QUAY0[2]), QUAY0[1], max(sg * -QUAY0[0], sg * -QUAY0[2]), QUAY0[3])
    dock = (sg * -DOCK0[0], DOCK0[1])
    out = sg                                                   # toward the isle's outer coast
    things = [("SM_Port_Warehouse", xc - out * 13.0, PORT_Y - 5.5, DOCK_Z, 0.0), ("SM_Port_Tower", xc - out * 24.0, PORT_Y - 8.5, DOCK_Z, 0.0),
              ("SM_Port_Crane", xc + out * 19.0, PORT_Y - 10.0, DOCK_Z, 180.0 if sg < 0 else 0.0)]
    # The ship at each harbour is the side's troop ship (SM_TroopShip, tagged TroopShip:<team>: where the game puts
    # that side's AVLTroopShip when play begins): across the pier's head, as on Realm v3 (its BERTH, turned to a pier
    # that runs south): 16.525 m out from the pier's land end, its bow toward the isle's outer coast.
    ship = (dock[0] + out * 0.625, dock[1] - 16.525, 180.0 if sg < 0 else 0.0)
    return dict(team=team, quay=q, dock=(dock, 0.0), things=things, ship=ship, sign=sg)


PORTS = [_port(-1.0, 0), _port(1.0, 1)]
SHIP = "SM_TroopShip"

# ---- buildings: name -> (mesh, x, y, z, yaw, team). Fronts face -Y (south) at yaw 0, -X (west) at yaw -90, +X at yaw 90.
KIND = {"SM_Dock": "Dock", "SM_Castle": "Castle", "SM_MineCliff": "Gold Mine", "SM_WatchTower": "Watch Tower", "SM_PlazaBanner": "Village Banner",
        "SM_Farmstead_A": "Farm", "SM_Farmstead_B": "Farm", "SM_Farmstead_C": "Farm"}
# Each side starts with its castle, its home mine in the peak's foot, two watch towers (one on the north-east
# headland, over the strait; one over the road's head) and TWO FARMS (the owner's call, 2026-11-29: no scenery that
# looks like a farm and is not one; the game's own farmsteads, tagged as every building of a side: they feed and house
# it from the first minute, their hands work the wheat, and they do not count against what it may raise).
_B0 = dict(
    castle0=("SM_Castle", -204.0, 92.0, PLATEAU_Z, 0.0, 0),
    mine0=("SM_MineCliff", -220.0, 131.0, PLATEAU_Z, 0.0, 0),               # in the peak's foot, facing south
    tower0=("SM_WatchTower", -104.0, 170.0, PLATEAU_Z, -90.0, 0),           # on the north-east headland, over the strait
    tower0b=("SM_WatchTower", -150.0, 53.0, PLATEAU_Z, 0.0, 0),             # over the road's head and the bay
    farm0a=("SM_Farmstead_A", -160.0, 101.0, PLATEAU_Z, 0.0, 0),
    farm0b=("SM_Farmstead_B", -147.0, 142.0, PLATEAU_Z, 0.0, 0),
)
BUILD = dict(_B0)
for _k, (_m, _x, _y, _z, _yaw, _t) in _B0.items():
    BUILD[_k.replace("0", "1")] = (_m, -_x, _y, _z, -_yaw, 1)
# The island's ONE mine (the owner, 2026-11-30: "one gold mine in the middle"; there were two, either side of the
# circle): on the island's middle line (x = 0: as far from either harbour), south of the stone circle, its mouth to
# the south. Each side keeps its home mine on its plateau.
BUILD["mine_c"] = ("SM_MineCliff", 0.0, -24.0, ISLE_Z, 0.0, "Neutral")
# the mines' crags: (x, y, radius, seed) behind each mine; and their hills (crest, reach, seed)
TORS = dict(mine0=(-220.0, 142.0, 13.0, 5), mine1=(220.0, 142.0, 13.0, 5), mine_c=(0.0, -13.0, 11.0, 9))
HILLS = dict(mine0=(6.0, (5.0, 8.0), 5), mine1=(6.0, (5.0, 8.0), 5), mine_c=(5.0, (4.0, 7.0), 9))
NEUTRAL_MINES = ("mine_c",)
HOME_MINES = ("mine0", "mine1")
FARMS = tuple(k for k in BUILD if k.startswith("farm"))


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
    GATE[_k] = front(_k, 1.5 if _k.startswith("mine") else (0.2 if _k.startswith("castle") else (1.2 if _k.startswith("farm") else 0.3)))
G_ = GATE

PLAZA0 = (-204.0, 76.0)
PLAZA1 = mx(PLAZA0)
SPAWN = (-204.0, 80.0, 0.0)         # x, y, facing (degrees from +X): in front of the player's castle, facing the channel
START1 = (204.0, 80.0, 180.0)
PLAYER_START = SPAWN
RALLY0 = (-186.0, 50.0)             # where each side's troops gather: by the road's head
RALLY1 = mx(RALLY0)
# the level's other markers (TargetPoints): the stone circle, each harbour, and one on each of the three lands (the
# path grid's ground is three pieces on this map: Landmass names the pieces that count, UVLGrid::IsMajor)
ZONES = dict(Henge=HENGE, HarbourW=((QUAY0[0] + QUAY0[2]) / 2.0, PORT_Y - 7.0), HarbourE=(-(QUAY0[0] + QUAY0[2]) / 2.0, PORT_Y - 7.0),
             BeachW=(-62.0, 6.0), BeachE=(62.0, 6.0))
LANDMASS = [PLAZA0, PLAZA1, (0.0, 40.0)]            # (the island's: north of the circle, clear of the mine's crag)
# the level ground to build on that has a name: (name, x, y, rx, ry)
PADS = [("island_north", 0.0, 40.0, 40.0, 14.0), ("island_south", 0.0, -40.0, 30.0, 12.0)]


def _roads():
    """The roads: (points [(x, y)], half width, surface). Cobbles on the plateaus (castle, plaza, mine, farms, towers,
    the road's head); dirt tracks on the island from the stone circle to each mine and to the beach either side."""
    P0 = PLAZA0
    knee = (-188.0, 56.0)
    lane = (-136.0, 118.0)
    mine = [
        ([G_["castle0"], P0], 1.8, COBBLE),
        ([P0, (-219.0, 84.0), (-223.0, 108.0), G_["mine0"]], 1.4, COBBLE),
        ([P0, knee, (_HEAD[0], _HEAD[1] + 4.0)], 2.0, COBBLE),                     # to the road's head
        ([knee, (-168.0, 44.0), G_["tower0b"]], 1.2, COBBLE),
        ([P0, (-182.0, 83.0), G_["farm0a"]], 1.4, COBBLE),
        ([G_["farm0a"], (-142.0, 92.0), lane, G_["farm0b"]], 1.2, COBBLE),
        ([lane, (-124.0, 150.0), (-114.0, 166.0), G_["tower0"]], 1.2, COBBLE),
        ([(HENGE[0], HENGE[1] - 4.0), (-15.0, 3.0), (-17.5, -25.0), (-9.0, -33.0), G_["mine_c"]], 1.2, DIRT),   # round the crag (and its mirror: the other side)
        ([(-HENGE_R - 2.0, HENGE[1]), (-40.0, 8.0), (-62.0, 6.0)], 1.2, DIRT),
    ]
    return mine + [([mx(p) for p in pts], w, sf) for (pts, w, sf) in mine]


PATHS = _roads()
APRONS = [G_[k] for k in G_]
PLAZAS = [PLAZA0, PLAZA1]

# The hillsides' forest: one tree in every FOREST_GRID x FOREST_GRID metres of the wild ground (jittered), FOREST_KEEP
# of them kept (more open than Realm v3's wood). It keeps ROAD_VERGE back from the road down, so the road and its
# torches show from above.
FOREST_GRID = 4.0
FOREST_KEEP = 0.68
RIDGE_KEEP = 0.35                # on the peaks' grassy ledges
ROAD_VERGE = 5.0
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


def peaks(X, Y):
    """The snowy peaks, metres over the plateau (0 outside them): a cone broken by a ridged sum, standing in columns
    cut into steps of half a metre to two metres (Realm v3's rock), a wall of 3 m and more from its foot. Each has
    its own seed: no two are alike."""
    out = np.zeros(X.shape)
    for (px, py, pr, ph, seed) in PEAKS:
        s = box(px - pr, py - pr, px + pr, py + pr, 14.0)
        x, y = X[s], Y[s]
        k = 31 * seed
        xw = x + (noise2(x, y, 16.0, 700 + k) - 0.5) * 12.0
        yw = y + (noise2(x, y, 16.0, 753 + k) - 0.5) * 12.0
        t = np.clip(1.0 - np.hypot(xw - px, yw - py) / pr, 0.0, 1.0)
        rd = ridged(x, y, 24.0, 740 + k)
        rd2 = ridged(x, y, 9.0, 750 + k, 3)
        foot = np.clip(t * 6.0, 0.0, 1.0)
        hp = ph * t ** 1.15 * (0.72 + 0.5 * rd) + 3.0 * (rd2 - 0.35) * foot + 2.5 * foot
        hp = hp + ((shash(x, y, 2.0, 796 + k) - 0.5) * 2.4 + (shash(x, y, 4.5, 797 + k, shear=0.37) - 0.5) * 3.0) * foot
        crag = noise2(x, y, 30.0, 790 + k, octaves=2)
        q = np.where(crag > 0.66, 2.0, np.where(crag > 0.45, 1.0, 0.5))
        hp = np.floor(hp / q + shash(x, y, 3.0, 795 + k)) * q
        hp = np.where(t > 0.02, np.maximum(hp, 3.0), 0.0)
        out[s] = np.maximum(out[s], hp)
    return np.round(out * 2.0) / 2.0


def road_z(t, a, b):
    """A road piece's height at t (0 .. 1) along it: even from end to end, eased at both."""
    ts = 0.5 * t + 0.5 * t * t * (3.0 - 2.0 * t)
    return a[2] + ts * (b[2] - a[2])


def terraces(X, Y, dp):
    """The hillsides south of the plateaus: -> (height, the cliffs between the terraces). Every cell takes the height
    of the nearest piece of its isle's road there (never under LOW_Z), of a place of SHELF0, or of the plateau; the
    edges wander (a slow noise on each distance), and where two heights meet the ground stands as a cliff in steps of
    two metres. So each leg of the road runs along a terrace of its own and the legs are parted by rock."""
    out = np.full(X.shape, PLATEAU_Z)
    scarp = np.zeros(X.shape, bool)
    for sg in (-1.0, 1.0):
        s = box(-HALF, -HALF, 0.0, 60.0) if sg < 0 else box(0.0, -HALF, HALF, 60.0)
        x, y = X[s], Y[s]
        sites = []
        for i, (name, a, b, hw, _sf, _k) in enumerate(RAMPS):
            if (a[0] < 0) != (sg < 0):
                continue
            e, t = seg_dist(x, y, a, b)
            e = np.maximum(e - hw, 0.0)
            wob = (noise2(x, y, 22.0, 520 + 7 * i, octaves=2) - 0.5) * 12.0 * np.clip(e / 10.0, 0.0, 1.0)
            sites.append((e + wob, np.maximum(road_z(t, a, b), LOW_Z)))
        for i, (sx, sy, sz) in enumerate(SHELF0):
            e = np.hypot(x - (sx if sg < 0 else -sx), y - sy)
            sites.append((e + (noise2(x, y, 22.0, 570 + 7 * i, octaves=2) - 0.5) * 10.0, np.full(x.shape, sz)))
        sites.append((np.maximum(-dp[s], 0.0) + RIM_HOLD, np.full(x.shape, PLATEAU_Z)))
        emin = np.minimum.reduce([e for e, _z in sites])
        ws = [np.exp(-(e - emin) / 1.3) for e, _z in sites]
        tot = np.add.reduce(ws)
        hv = np.add.reduce([w * z for w, (_e, z) in zip(ws, sites)]) / tot
        spread = np.add.reduce([w * np.abs(z - hv) for w, (_e, z) in zip(ws, sites)]) / tot      # (two places of one height: no cliff between them)
        roll = (noise2(x, y, 18.0, 901, octaves=2) - 0.5) * 2.0 + (noise2(x, y, 5.0, 903) - 0.5) * 0.5
        level = np.round((hv + roll) / 0.5) * 0.5
        rock = np.floor(hv / 2.0 + 0.2 + shash(x, y, 2.5, 931) * 0.6) * 2.0
        cl = spread > 0.3
        out[s] = np.clip(np.where(cl, rock, level), LOW_Z - 1.0, PLATEAU_Z)
        scarp[s] = cl
    return out, scarp


def stream_fields(X, Y, dl):
    """The streams on the bluffs: -> (the bed, the fall's curtain, the water kept clear at its foot). A bed half a
    block under the bluff from the spring's pool along STREAM0, widening; where it comes to the cliff's edge (the
    coast as it is, a metre in) the bed ends in a lip, and the water falls from it straight into the sea: a curtain
    three cells thick. No rock stands in the water before it."""
    bed = np.zeros(X.shape, bool)
    curtain = np.zeros(X.shape, bool)
    clear = np.zeros(X.shape, bool)
    lips = []
    for sg in (-1.0, 1.0):
        pts = STREAM0 if sg < 0 else [mx(p) for p in STREAM0]
        s = box(min(p[0] for p in pts), min(p[1] for p in pts), max(p[0] for p in pts), max(p[1] for p in pts), 30.0)
        x, y = X[s], Y[s]
        total = sum(math.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(pts[:-1], pts[1:]))
        best = np.full(x.shape, 1e9)
        along = np.zeros(x.shape)
        acc = 0.0
        for a, b in zip(pts[:-1], pts[1:]):
            ln = math.hypot(b[0] - a[0], b[1] - a[1])
            e, t = seg_dist(x, y, a, b)
            take = e < best
            best = np.where(take, e, best)
            along = np.where(take, acc + t * ln, along)
            acc += ln
        hw = STREAM_HW[0] + (STREAM_HW[1] - STREAM_HW[0]) * np.clip(along / total, 0.0, 1.0) ** 2
        a, b = pts[-2], pts[-1]
        ln = math.hypot(b[0] - a[0], b[1] - a[1])
        ux, uy = (b[0] - a[0]) / ln, (b[1] - a[1]) / ln
        past = (x - b[0]) * ux + (y - b[1]) * uy                       # metres past the bed's last point, along its last stretch
        across = np.abs(-(x - b[0]) * uy + (y - b[1]) * ux)
        lip = -8.0
        for q in np.arange(-8.0, 30.0, 0.25):                           # the lip: the last place on that line a metre inside the coast
            i = int(np.clip((b[0] + ux * q + HALF) / CELL, 0, N - 1))
            j = int(np.clip((b[1] + uy * q + HALF) / CELL, 0, N - 1))
            if dl[i, j] < 1.0:
                break
            lip = q
        pool = np.hypot(x - pts[0][0], y - pts[0][1]) + (noise2(x, y, 3.0, 78) - 0.5) * 1.6 < POOL_R
        run = ((best <= hw) | ((past > 0.0) & (across <= STREAM_HW[1]))) & (past <= lip)
        bed[s] = run | pool
        curtain[s] = (past > lip) & (past <= lip + 0.75) & (across <= STREAM_HW[1])
        clear[s] = (past > lip) & (past <= lip + 6.0) & (across <= STREAM_HW[1] + 1.5)
        lips.append((round(b[0] + ux * lip, 2), round(b[1] + uy * lip, 2)))
    return bed, curtain, clear, lips


def ramp_fields(X, Y, h, mtn):
    """Shapes the roads into the ground: -> (h, floor mask, surface (-1: none), the shoulders, the sheet).
    Each piece is a spur (Realm v3's base ramp): its height runs evenly from end to end (eased at both), the ground
    beside its walking width may differ from it by 1 m in every 2 m away (steeper further out), so its shoulders slope
    and the hillside rises and falls to them."""
    floor = np.zeros(X.shape, bool)
    shoulder = np.zeros(X.shape, bool)
    sheet = np.full(X.shape, np.nan)
    surf = np.full(X.shape, -1, np.int8)
    rag = (noise2(X, Y, 2.2, 5) - 0.5) * 0.7
    for (_name, a, b, hw, sf, k) in RAMPS:
        s = box(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1]), hw + 40.0)
        e, t = seg_dist(X[s], Y[s], a, b)
        zs = road_z(t, a, b)
        hwv = hw + 2.0 * np.abs(2.0 * t - 1.0) ** 3                   # (wider at its ends: the hairpins, the rim, the quay)
        d = np.clip(e - hwv, 0.0, None)
        lim = k * d + 1.5 * np.clip(d - 12.0, 0.0, None)
        h0 = h[s]
        rock = mtn[s]
        cut = np.clip(h0, zs - 3.0 * np.ceil(d), zs + 3.0 * np.ceil(d))
        bound = np.where(rock, cut, np.clip(h0, zs - lim, zs + lim))
        fl = e <= hwv
        mask = fl | ((bound != h0) & ~rock)
        top = np.where(fl, zs, bound)                                 # the true slope
        h[s] = np.where(mask, np.floor((top - 0.03) / 0.25) * 0.25, bound)
        sheet[s] = np.where(mask, top, sheet[s])
        shoulder[s] |= mask & ~fl
        floor[s] |= fl
        worn = fl & (e < 2.6 + rag[s] * 1.6) & (noise2(X[s], Y[s], 7.0, 909) > 0.16)      # the road: worn earth, grass at its edges
        surf[s] = np.where(worn, sf, np.where(fl & (surf[s] == sf), -1, surf[s]))
    return h, floor, surf, shoulder & ~floor, sheet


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


def heights():
    X, Y = grid()
    n1, n2 = noise2(X, Y, 14.0, 3), noise2(X, Y, 7.0, 17)
    R = {}
    AX = -np.abs(X)                                                  # (the west isle's own x on both: what is the same for the two sides)

    # ---- the coasts: metres inside the land (> 0). Each isle's own line, broken by coves and buttresses (a slow
    # noise, a quick one, and narrow inlets where a ridged noise runs high); calm at the harbours, by the roads and
    # where the streams fall
    crag_i = (noise2(X, Y, 6.0, 11) - 0.5) * 3.0 + (noise2(X, Y, 24.0, 12) - 0.5) * 6.0
    crag = (noise2(X, Y, 6.0, 11) - 0.5) * 3.5 + (noise2(X, Y, 15.0, 12) - 0.5) * 8.0 + (noise2(X, Y, 44.0, 14, octaves=2) - 0.5) * 12.0
    crag = crag - np.clip((ridged(X, Y, 36.0, 15, 3) - 0.72) / 0.16, 0.0, 1.0) * 9.0
    calm_c = np.ones(X.shape)
    for pt in PORTS:
        q = pt["quay"]
        calm_c *= np.clip((np.hypot(X - (q[0] + q[2]) / 2, Y - (q[1] + q[3]) / 2) - 34.0) / 14.0, 0.0, 1.0)
    for (_n, a, bb, hw, _s, _k) in RAMPS:
        calm_c *= 0.25 + 0.75 * np.clip((seg_dist(X, Y, a, bb)[0] - hw - 14.0) / 14.0, 0.0, 1.0)
    for end in (STREAM0[-1], mx(STREAM0[-1])):
        calm_c *= np.clip((np.hypot(X - end[0], Y - end[1]) - 7.0) / 10.0, 0.0, 1.0)
    for k in BUILD:                                                  # (a tower on a headland keeps its ground)
        if BUILD[k][5] != "Neutral":
            calm_c *= 0.3 + 0.7 * np.clip((np.hypot(X - BUILD[k][1], Y - BUILD[k][2]) - 22.0) / 14.0, 0.0, 1.0)
    dl = np.full(X.shape, -1e9)
    for coast in COASTS:
        s = poly_box(coast, 40.0)
        dl[s] = np.maximum(dl[s], sdist(X[s], Y[s], coast))
    dl = dl + crag * calm_c                                          # the two isles
    di = np.full(X.shape, -1e9)
    s = poly_box(ISLE, 40.0)
    di[s] = sdist(X[s], Y[s], ISLE) + crag_i[s] * 0.35               # the island
    isd = np.full(X.shape, -1e9)
    for (ix, iy, r) in ISLETS:
        isd = np.maximum(isd, softground.islet(X, Y, ix, iy, r, crag_i * 0.25, p=2.4))

    # ---- the isles: the plateau in the north (its south rim the same on both sides), the terraces south of it, the peaks
    dp = np.full(X.shape, -1e9)
    for plat, sg in ((PLAT0, -1.0), (PLAT1, 1.0)):
        s = box(-HALF, -HALF, 0.0, HALF) if sg < 0 else box(0.0, -HALF, HALF, HALF)
        dp[s] = sdist(X[s], Y[s], plat)
    head = np.hypot(AX - _HEAD[0], Y - _HEAD[1])
    dp = dp + (noise2(AX, Y, 20.0, 31) - 0.5) * 6.0 * np.clip((head - 14.0) / 12.0, 0.0, 1.0)
    hill, scarp = terraces(X, Y, dp)
    hl = np.where(dp > 0, PLATEAU_Z, hill)
    pk = peaks(X, Y)
    mtn = (pk >= 1.5) & (dl > 0) & (dp > 0)
    hl = np.where(mtn, PLATEAU_Z + pk, hl)
    # (the sea cliffs: the land stands up from its lowest ledge in steps of two metres, a metre or so deep each, steeper
    # in some stretches than in others; calm at a mine, a road, a quay and a stream's fall)
    calm = np.ones(X.shape)
    for k in HOME_MINES:
        calm *= np.clip((np.hypot(X - BUILD[k][1], Y - BUILD[k][2]) - 12.0) / 10.0, 0.0, 1.0)
    for (_n, a, bb, hw, _s, _k) in RAMPS:
        calm *= np.clip((seg_dist(X, Y, a, bb)[0] - hw - 2.0) / 8.0, 0.0, 1.0)
    for end in (STREAM0[-1], mx(STREAM0[-1])):
        calm *= np.clip((np.hypot(X - end[0], Y - end[1]) - 5.0) / 6.0, 0.0, 1.0)
    steep = 0.30 + 0.22 * noise2(X, Y, 30.0, 19, octaves=2)
    wf = np.maximum(2.5, steep * (hl - FOOT_Z)) + (n1 - 0.5) * 2.0
    d = dl + (n2 - 0.5) * 3.0 * calm
    prof = np.clip(d / wf, 0.0, 1.0)
    h = np.where(d >= wf, hl, np.minimum(hl, FOOT_Z + np.ceil(prof * (hl - FOOT_Z) / 2.0) * 2.0))
    flank = (dl > 0) & (d < wf)
    R["mountain"] = mtn
    R["islet"] = isd > 0
    R["scarp"] = scarp & (dl > 0) & (dp <= 0) & ~flank
    inner = (dl > 0) & (d > wf + 2.0) & (dp > 3.0) & ~mtn            # the plateaus' tops, in from the rim

    # ---- the island: level, low; the islets: rock (the small ones stand as stacks)
    isle = di > 0
    h = np.where(isle, ISLE_Z, h)
    hi = SEA + 1.0 + np.floor((np.clip(isd, 0.0, None) * 1.3 + shash(X, Y, 1.5, 61) * 1.6) / 0.5) * 0.5
    h = np.where(isd > 0, np.minimum(hi, SEA + 8.0), h)

    # ---- the mines' crags: rock that rises in shelves, the mine in its face
    tor = np.zeros(X.shape, bool)
    for key, (tx, ty, tr, seed) in TORS.items():
        s = box(tx - tr, ty - tr, tx + tr, ty + tr, 14.0)
        x, y = X[s], Y[s]
        base = BUILD[key][3]
        sg = 1.0 if tx < 0 else -1.0
        ang = np.arctan2(y - ty, (x - tx) * sg)
        dt = np.hypot(x - tx, y - ty) - (n2[s] - 0.5) * 3.0 + 1.8 * np.sin(ang * 2 + 0.7 + seed) + 1.2 * np.sin(ang * 3 + 2.1) + 0.8 * np.sin(ang * 5 + 4.0)
        m = dt < tr
        up = np.clip(tr - dt, 0.0, None)
        tq = 1.0 + np.floor(shash(x, y, 2.5, 430 + seed) * 2.6)            # (shelves of one, two and three metres, by the block)
        th = up / 1.5 + np.clip(up - 8.0, 0.0, None) * 0.9
        hh = np.where(m, np.maximum(h[s], base + np.clip(np.ceil(th / tq) * tq, 1.0, 9.0)), h[s])
        crest, reach, hseed = HILLS[key]
        mh = minehill.hill(x, y, BUILD[key][1], BUILD[key][2], BUILD[key][4], crest, reach, hseed, noise2(x, y, 7.0, 400 + hseed))
        hh = np.where(mh > 0, np.maximum(hh, base + mh), hh)
        land_here = (dl[s] > 0) | (di[s] > 0)
        h[s] = np.where(land_here, hh, h[s])
        tor[s] |= (m | (mh > 0)) & land_here
    R["tor"] = tor

    # ---- the roads down to the harbours
    h, rfloor, rsurf, rshoulder, sheet = ramp_fields(X, Y, h, mtn)
    R["shoulder"] = rshoulder
    R["flank"] = flank = flank & ~rshoulder & ~rfloor

    # ---- where the land ends, the quays
    dc = np.maximum(np.maximum(dl, di), isd)
    quay = np.zeros(X.shape, bool)
    for pt in PORTS:
        quay |= in_rect(X, Y, pt["quay"])
    dc = np.where(quay | (rfloor & (dl > -4.0)), np.maximum(dc, 3.0), dc)
    h = np.where(quay & ~rfloor, DOCK_Z, h)

    # ---- the rock the mines are set in, the buildings' pads
    for k in BUILD:
        if BUILD[k][0] == "SM_MineCliff":
            h = np.where(behind(k, X, Y) & (dc > 0), np.maximum(h, BUILD[k][3] + 5.0), h)
    pads = [footprint(k, 1.0) for k in BUILD]
    for k, (x0, y0, x1, y1, z) in zip(BUILD, pads):
        if BUILD[k][0] == "SM_MineCliff":
            h, _bay = minehill.embed(X, Y, h, BUILD[k][1], BUILD[k][2], BUILD[k][3], BUILD[k][4])
        else:
            h = np.where(in_rect(X, Y, (x0, y0, x1, y1)), z, h)

    # ---- the streams: the bed on the bluff, its banks held up to the cliff's edge (so the lip stands out of the
    # cliff as a spout), the fall, clear water at its foot
    bed, curtain, clear, lips = stream_fields(X, Y, dl)
    bed &= ~rfloor & ~rshoulder
    bank = dilate(bed, 5) & ~bed & ~curtain & ~clear & (dc > -1.5) & ~rfloor & ~rshoulder
    h = np.where(bank, np.maximum(h, BLUFF_Z), h)
    h = np.where(bed, BLUFF_Z - 0.5, h)
    dc = np.where(bed | bank, np.maximum(dc, 0.5), dc)
    dc = np.where(curtain | clear, np.minimum(dc, -4.0), dc)
    R["brook"] = bed
    R["falls"] = bed | curtain
    R["falls_top"] = np.where(bed | curtain, BLUFF_Z - 0.25, np.nan).astype(np.float32)
    R["lips"] = lips

    # ---- the sea: ragged rock ledges on the cliffs' edges, rocks standing in the water at their feet, the bed.
    # The island keeps a clean edge: the shore maker builds its beach (and takes low ledges and rocks for its own).
    land = dc > 0
    cliffy = (dl > -6.0) | (isd > -6.0)
    blk = shash(X, Y, 1.5, 7, shear=0.4)
    blk2 = shash(X, Y, 0.75, 9)
    keep_c = rfloor | dilate(quay, 8) | ~cliffy | R["falls"] | bank
    cut1 = land & (dc < 1.3) & (blk > 0.62) & ~keep_c
    cut2 = land & (dc < 2.6) & (dc >= 1.3) & (blk > 0.8) & ~keep_c
    h = np.where(cut1, np.maximum(h - 1.0 - np.round(blk2 * 3.0) * 0.5, SEA + 0.5), h)
    h = np.where(cut2, np.maximum(h - 0.5 - np.round(blk2) * 0.5, SEA + 0.5), h)
    h = np.where(~land, SEABED, h)
    rocks = ~land & (dc > -3.2) & (blk > 0.52) & ~dilate(quay, 10) & cliffy & ~R["falls"] & ~clear
    h = np.where(rocks, SEA - 0.5 + np.round(blk2 * 5.0) * 0.5 * (1.0 + dc / 3.2), h)
    sea = ~land
    R["cut"] = cut1 | cut2
    deck = np.zeros(X.shape, bool)
    for pt in PORTS:                                                        # the piers' planks (SM_Dock: 3 m wide, 9 m long, a head 8 x 3.5 m)
        (dx, dy), _yaw = pt["dock"]
        lx, ly = X - dx, Y - dy
        deck |= ((np.abs(lx) <= 1.5) & (ly <= 0.25) & (ly >= -9.0)) | ((np.abs(lx) <= 4.0) & (ly <= -9.0) & (ly >= -12.5))

    # (the sheet lies only where the voxels are still the road's and its shoulders')
    sheet = np.where(np.isfinite(sheet) & land & (h == np.floor((sheet - 0.03) / 0.25) * 0.25), sheet, np.nan)
    R["shoulder"] = rshoulder = rshoulder & np.isfinite(sheet)

    # ---- what is what
    west = X < 0
    top0 = inner & (h == PLATEAU_Z)
    tops = {"isle0": top0 & west, "isle1": top0 & ~west}
    zone = di > -16.0                                                       # the island and the water round it
    floor_i = isle & (h == ISLE_Z)
    roads, road_d = path_fields(X, Y)
    path = (roads >= 0) | rfloor
    steep = (h - min_near(h, 2)) >= 0.75
    # where people go: the plateaus (with the mines' crags), the roads, the quays, the island
    region = inner | rfloor | quay
    for k in BUILD:
        region |= in_rect(X, Y, footprint(k, 0.5)[:4])
    region &= ~rshoulder
    region &= land
    region |= deck | zone
    wild = (land & ~region) | (tor & ~rfloor) | sea
    open_ = (top0 | floor_i) & ~wild

    # ---- where nobody may go (the hidden walls stand on its edge): everything outside that region (the hillsides, the
    # peaks, the cliffs, the open sea) and the rim of every drop inside it. Not the roads, and nothing on the island.
    rimdrop = (h - min_near(h, 4) > 1.5) & region & ~path & ~tor & ~quay & ~deck & ~zone
    hazard = (~region) | rimdrop
    hazard &= ~rfloor
    R.update(tops=tops, n1=n1, n2=n2, bank=np.zeros(X.shape, bool), mound=np.zeros(X.shape, bool), basin=floor_i, isle=isle, zone=zone)
    hd = np.hypot(X - HENGE[0], Y - HENGE[1])
    R["henge"] = np.where(hd < 3.6, 2, np.where((hd > 6.0) & (hd < 7.6), 1, 0)).astype(np.int8)
    none = np.zeros(X.shape, bool)
    return dict(X=X, Y=Y, h=h, land=land, dc=dc, dl=dl, di=di, dp=dp, sea=sea & ~rocks, rocks=rocks, deck=deck, quay=quay, wet=none, wz=np.full(X.shape, np.nan, np.float32),
                path=path, roads=roads, road_d=road_d, rfloor=rfloor, rsurf=rsurf, pads=pads, hazard=hazard, corridor=none, R=R, wild=wild, open=open_,
                region=region, rim=rimdrop, steep=steep, sheet=sheet, top=np.where(np.isfinite(sheet), sheet + 0.03, h))


def surface(G):
    X, Y, h, R = G["X"], G["Y"], G["h"], G["R"]
    s = np.zeros(X.shape, np.int8)
    hs = shash(X, Y, 0.5, 13)
    drop = h - min_near(h, 2)
    rise = max_near(h, 2) - h
    mtn, wild = R["mountain"], G["wild"]
    # the hillsides: grass, earth and moss in patches
    slope = wild & ~mtn & ~R["flank"] & ~R["tor"] & G["land"] & ~R["islet"]
    s[slope & (noise2(X, Y, 5.0, 41) > 0.7)] = DIRT
    s[slope & (noise2(X, Y, 3.0, 61) > 0.78)] = MOSSY
    # the cliffs between the terraces: rock where the ground steps, grass on what is level
    crag = slope & ((drop >= 1.0) | (rise >= 1.0) | (R["scarp"] & (hs > 0.5)))
    s[crag] = np.where(hs[crag] > 0.42, STONE, MOSSY)
    # the peaks: rock; grass on the low ledges, snow up high (on what is level enough to hold it)
    ledge = mtn & (drop < 0.75) & (h < PLATEAU_Z + 7.0 + (noise2(X, Y, 22.0, 97) - 0.5) * 6.0) & (noise2(X, Y, 9.0, 98) > 0.35)
    rock = mtn & ~ledge
    high = np.clip((h - PLATEAU_Z - 5.0) / 14.0, 0.0, 1.0)
    s[rock] = np.where(hs[rock] > 0.55 - 0.3 * high[rock], STONE, MOSSY)
    snow = mtn & (h > PLATEAU_Z + SNOW_UP + (noise2(X, Y, 12.0, 99) - 0.5) * 7.0) & ((drop < 2.0) | (hs > 0.35))
    s[snow] = SNOW
    # the sea cliffs, the crags
    cliff = (R["flank"] | R["tor"]) & wild
    s[cliff] = np.where(hs[cliff] > 0.45, STONE, MOSSY)
    s[R["flank"] & wild & (drop < 0.5) & (rise < 0.5) & (hs > 0.7) & (h > FOOT_Z + 3.0)] = GRASS
    s[R["tor"] & wild & (drop < 0.5) & (rise < 0.5) & (hs > 0.55)] = GRASS
    isl = R["islet"] & G["land"]                                           # the islets: rock, grass on their crowns
    s[isl] = np.where((drop[isl] < 0.5) & (h[isl] > SEA + 3.0) & (hs[isl] > 0.25), GRASS, np.where(hs[isl] > 0.45, STONE, MOSSY))
    edge = G["region"] & ~wild & (drop >= 2.0) & (hs > 0.5)              # the rim of a cliff: moss among the grass
    s[edge] = MOSSY
    # where people go: grass, a little earth and moss
    tame = G["region"] & ~wild
    s[tame & (noise2(X, Y, 5.0, 43) > 0.84)] = DIRT
    s[tame & (noise2(X, Y, 3.0, 63) > 0.86)] = MOSSY
    hg = R["henge"]                                                         # the stone circle's old paving
    s[(hg == 2) & tame] = np.where(hs[(hg == 2) & tame] > 0.25, COBBLE, MOSSY)
    s[(hg == 1) & tame & (hs > 0.2)] = np.where(hs[(hg == 1) & tame & (hs > 0.2)] > 0.55, STONE, MOSSY)
    rd = G["roads"] >= 0
    s[rd & ~wild] = G["roads"][rd & ~wild]
    rs = G["rsurf"] >= 0
    s[rs] = G["rsurf"][rs]
    s[G["quay"]] = np.where(hs[G["quay"]] > 0.3, COBBLE, STONE)
    s[rs] = G["rsurf"][rs]
    cut = R["cut"]
    s[cut] = np.where(hs[cut] > 0.5, STONE, MOSSY)
    bank = dilate(R["brook"], 3) & ~R["brook"] & G["land"]               # the streams: stone banks, a gravel bed
    s[bank] = np.where(hs[bank] > 0.4, STONE, MOSSY)
    s[R["brook"]] = np.where(hs[R["brook"]] > 0.4, GRAVEL, STONE)
    s[G["rocks"]] = np.where(hs[G["rocks"]] > 0.6, MOSSY, STONE)
    s[G["sea"]] = GRAVEL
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

    def both(self, mesh, x, y, yaw=0.0, scale=1.0, z=None, dz=0.0, group="village", r=None):
        """A thing of the player's half of the map and its twin in the enemy's (mirrored: its front stays its front)."""
        self.add(mesh, x, y, yaw, scale, z, dz, group, r=r)
        if abs(x) > 1e-6:
            self.add(mesh, -x, y, -yaw, scale, z, dz, group, r=r)

    def building(self, mesh, x, y, z, yaw, team, group="buildings", tags=None):
        self.add(mesh, x, y, yaw, z=z, group=group, team=team, tags=tags)
        for pr in meta(mesh).get("props", []):
            px, py = rot(pr["pos"][0], pr["pos"][1], yaw)
            # (a farm's wheat and animals too: the level's own actors, which the game hides when a farm of the map's own falls,
            # UVLConstruction's HideLevelPropsOfFallen)
            self.add(pr["mesh"], x + px, y + py, yaw + float(pr.get("yaw", 0.0)), float(pr.get("scale", 1.0)), z=z + pr["pos"][2], group="props")

    def tree(self, kind, x, y, yaw=0.0, scale=1.0, group="forest", z=None):
        r = {"A": 1.6, "B": 1.5, "C": 1.1, "D": 0.7}[kind] * scale
        self.add("SM_Tree2_%s_Trunk" % kind, x, y, yaw, scale, z=z, dz=-0.15, group=group, r=r)
        self.add("SM_Tree2_%s_Leaves" % kind, x, y, yaw, scale, z=z, dz=-0.15, group=group)
        self.trees.append((x, y, kind, scale))

    def trees2(self, kind, x, y, yaw, scale, group, z=None):
        self.tree(kind, x, y, yaw, scale, group, z)
        self.tree(kind, -x, y, 180.0 - yaw, scale, group, z)


def rect_gap(x, y, f):
    return math.hypot(max(f[0] - x, 0.0, x - f[2]), max(f[1] - y, 0.0, y - f[3]))


_FOOT_ = {k: footprint(k) for k in BUILD}


def tree_blocked(x, y, kind, scale=1.0, margin=BUILD_MARGIN):
    """Would this tree stand in or right against a building (its footprint and its gate)?"""
    reach = TREE_CLEAR[kind] * scale + margin
    for k in BUILD:
        if rect_gap(x, y, _FOOT_[k]) < reach:
            return k
    for k, (gx, gy) in GATE.items():
        if math.hypot(x - gx, y - gy) < reach + 3.0:
            return k + " gate"
    return None


def forest_spots(G, s):
    """The hillsides' forest and the peaks' few trees: [(x, y, z, kind, scale)], the whole map (each isle its own).
    One candidate in every FOREST_GRID metres, jittered; kept where the ground is wild land, not rock, level enough
    for a trunk, far enough from where people go that the crown does not hang over, and ROAD_VERGE back from the road."""
    X, Y, h, R = G["X"], G["Y"], G["h"], G["R"]
    mtn = R["mountain"]
    wood = G["wild"] & G["land"] & ~R["flank"] & ~R["tor"] & ~R["cut"] & (G["dc"] > 2.6) & ~G["path"] & ~dilate(G["quay"], 12) & ~dilate(R["brook"], 8)
    wood &= ~dilate(G["rfloor"], int(ROAD_VERGE / CELL)) & ~dilate(R["scarp"], 6)        # (and off the cliffs between the terraces: the rock shows)
    wood &= np.where(mtn, s == GRASS, np.isin(s, (GRASS, DIRT, MOSSY)))
    wood &= (G["dl"] > 0)                                                  # (the isles: the islets are bare rock)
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
        n5, n8 = near[1][ci, cj], near[2][ci, cj]
        for q in range(len(ci)):
            if int(cid[q]) in seen:
                continue
            if r0[q] > (RIDGE_KEEP if m[q] else FOREST_KEEP):
                seen.add(int(cid[q]))
                continue
            kind = "D"
            if not m[q]:
                if r1[q] < 0.008 and n8[q]:
                    kind = "A" if r1[q] < 0.004 else "B"
                elif r1[q] < 0.09 and n5[q]:
                    kind = "C"
            seen.add(int(cid[q]))
            spots.append((float(x[q]), float(y[q]), float(max(lo[q], G["top"][ci[q], cj[q]] - 0.3)), kind, float(0.85 + r2[q] * 0.35)))
    return spots


def things(G, s):
    X, Y, h, R = G["X"], G["Y"], G["h"], G["R"]
    sc = Scene(G, s)
    rng = np.random.default_rng(20261129)
    wild = G["wild"]

    # ---- the buildings (with what their sidecars ask to have placed with them), the banners
    for key, (mesh, x, y, z, yaw, team) in BUILD.items():
        sc.building(mesh, x, y, z - 0.01, yaw, team, tags=(["Mounded"] if mesh == "SM_MineCliff" else None))
    for pt in PORTS:                                                      # the harbours: the pier and its ship, what stands on the quay
        (dx, dy), dyaw = pt["dock"]
        sc.building("SM_Dock", dx, dy, DOCK_Z, dyaw, pt["team"])
        ship = sc.add(SHIP, pt["ship"][0], pt["ship"][1], pt["ship"][2], z=SEA, group="props", tags=["TroopShip:%d" % pt["team"]])
        ship["cloth"] = pt["team"]
        for (mesh, x, y, z, yaw) in pt["things"]:
            sc.add(mesh, x, y, yaw, z=z, group="port", r=3.0, team=pt["team"])
    sc.add("SM_PlazaBanner", PLAZA0[0], PLAZA0[1], z=PLATEAU_Z, r=1.3, team=0)
    sc.add("SM_PlazaBanner", PLAZA1[0], PLAZA1[1], z=PLATEAU_Z, r=1.3, team=1)

    # ---- the stone circle: standing stones round the old paving, the great arch at its north, fallen ones inside
    for k in range(12):
        a = math.radians(90.0 + 30.0 * k)
        x, y = HENGE[0] + HENGE_R * math.cos(a), HENGE[1] + HENGE_R * math.sin(a)
        face = math.degrees(a) - 90.0
        if k == 0:
            sc.add("SM_Ruin_Arch", x, y, face, z=ISLE_Z, group="ruins", r=2.6)
        elif k == 6:
            continue                                                       # (the way in, from the south)
        else:
            sc.add("SM_Ruin_Pillar_A" if k % 2 == 0 else "SM_Ruin_Pillar_B", x, y, face, z=ISLE_Z, group="ruins", r=1.2)
    for (mesh, dx, dy, yaw) in (("SM_Ruin_Block", -4.6, 2.6, 25.0), ("SM_Ruin_Pillar_C", -15.5, -5.5, 200.0), ("SM_Ruin_Block", -16.5, 6.0, 70.0)):
        sc.both(mesh, HENGE[0] + dx, HENGE[1] + dy, yaw, z=ISLE_Z, group="ruins", r=1.4)
    # the contested mines' banners (the level's builder gives them purple cloth: cloth "neutral")
    for k in NEUTRAL_MINES:
        for along in (-9.5, 9.5):
            p = front(k, 1.0, along)
            it = sc.add("SM_PlazaBanner", p[0], p[1], BUILD[k][4], scale=1.25, z=ISLE_Z, group="ruins", r=1.4)
            it["cloth"] = "neutral"

    f0 = footprint("farm0a")
    clutter = [("SM_FlowerPlanter", front("castle0", 1.0, -3.6), 0), ("SM_FlowerPlanter", front("castle0", 1.0, 3.6), 0),
               ("SM_MineCart", front("mine0", 1.0, 3.0), BUILD["mine0"][4]), ("SM_Barrel", front("mine0", 0.6, -3.0), 0), ("SM_Crate", front("mine0", 1.2, -4.0), 30),
               ("SM_Signpost", (_HEAD[0] + 8.5, _HEAD[1] + 7.0), 200), ("SM_HayStack", (f0[2] + 3.0, f0[1] + 6.0), 100), ("SM_HayStack", (f0[2] + 2.2, f0[1] + 11.0), 75),
               ("SM_HayBale", (f0[2] + 3.4, f0[1] + 13.5), 20),
               ("SM_Barrel", (QUAY0[2] - 2.0, PORT_Y - 2.0), 0), ("SM_Crate", (QUAY0[2] - 3.4, PORT_Y - 2.4), 15), ("SM_CrateStack", (QUAY0[0] + 9.5, PORT_Y - 12.0), 0)]
    for (mesh, (x, y), yaw) in clutter:
        sc.both(mesh, x, y, yaw, r=0.9)
    for (mesh, (x, y), yaw) in (("SM_MineCart", front("mine_c", 1.0, 3.2), 0), ("SM_Crate", front("mine_c", 0.8, -3.4), 30), ("SM_Barrel", front("mine_c", 0.6, -4.4), 0)):
        sc.add(mesh, x, y, yaw, r=0.9)                                      # (the island's mine is on the middle line: placed once)

    def cell(x, y):
        return int(np.clip((x + HALF) / CELL, 2, N - 3)), int(np.clip((y + HALF) / CELL, 2, N - 3))

    def level(x, y, r=2):
        i, j = cell(x, y)
        i0, i1, j0, j1 = max(i - r, 0), min(i + r, N - 1), max(j - r, 0), min(j + r, N - 1)
        v = (h[i0, j], h[i, j], h[i1, j], h[i, j0], h[i, j1])
        return max(v) - min(v) <= 0.0

    rects = [p[:4] for p in G["pads"]]

    def on_pad(x, y, pad=0.6):
        for (x0, y0, x1, y1) in rects:
            if x0 - pad < x < x1 + pad and y0 - pad < y < y1 + pad:
                return True
        if math.hypot(x - HENGE[0], y - HENGE[1]) < HENGE_R + 2.5:
            return True
        return math.hypot(x - PLAZA0[0], y - PLAZA0[1]) < 5.5 or math.hypot(x - PLAZA1[0], y - PLAZA1[1]) < 5.5

    path_d = G["road_d"]

    def free(x, y, r, path_gap=0.5, allow_pad=False):
        i, j = cell(x, y)
        if s[i, j] in (COBBLE, PLANK, GRAVEL) or G["hazard"][i, j] or not G["land"][i, j] or wild[i, j] or G["quay"][i, j] or G["rfloor"][i, j]:
            return False
        if path_d[i, j] < path_gap + r or not level(x, y, max(1, int(r / CELL))):
            return False
        if not allow_pad and on_pad(x, y, 0.4 + r):
            return False
        return not sc.solid.hits(x, y, r)

    # ---- lantern posts along the player's cobbled roads, alternating sides (and their twins)
    for pts, w, surf in PATHS[:len(PATHS) // 2]:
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
                    if free(x, y, 0.45, 0.25) and free(-x, y, 0.45, 0.25):
                        sc.both("SM_LanternPost", x, y, r=1.0)
                        run, side = 0.0, -side
                d += 0.5
                run += 0.5
    for (dx, dy) in ((-4.6, 2.6), (4.4, -3.0), (3.2, 4.0), (-3.4, -4.4)):
        x, y = PLAZA0[0] + dx, PLAZA0[1] + dy
        if free(x, y, 0.4, 0.2, allow_pad=True):
            sc.both("SM_LanternPost_Tall", x, y, yaw=math.degrees(math.atan2(PLAZA0[1] - y, PLAZA0[0] - x)) + 90.0, r=1.0)

    # ---- the road down to the harbour: its torches (tall lantern posts on both its edges, turn about, 9 m apart, and
    # a pair at each hairpin), a banner of the side's cloth at its head, at each hairpin and at its foot, and a rail
    # fence along the edge that looks down the hill (scenery: instances of the level's forest, nothing stops at it;
    # the hidden wall stands there). All on the road's own ground, hard by its edge.
    def banner(x, y, yaw):
        for sgn, team in ((1.0, 0), (-1.0, 1)):
            it = sc.add("SM_PlazaBanner", sgn * x, y, sgn * yaw, group="village", r=1.2)
            it["cloth"] = team
            it["plain"] = True

    side = 1
    for (name, a, b, hw, _sf, _k) in RAMPS[:len(RAMPS) // 2]:
        L = math.hypot(b[0] - a[0], b[1] - a[1])
        ux, uy = (b[0] - a[0]) / L, (b[1] - a[1]) / L
        face = math.degrees(math.atan2(uy, ux))
        if name.startswith("turn"):
            for sd in (-1, 1):
                sc.both("SM_LanternPost_Tall", (a[0] + b[0]) / 2.0 - uy * sd * (hw + 0.8), (a[1] + b[1]) / 2.0 + ux * sd * (hw + 0.8),
                        yaw=face + (0.0 if sd > 0 else 180.0), r=0.8)
            out = 1.0 if a[0] < -200.0 else -1.0                            # (the hairpin's outer side: west of the first, east of the second)
            banner((a[0] + b[0]) / 2.0 - out * (hw - 0.6), (a[1] + b[1]) / 2.0, 90.0 * out)
            continue
        d = 6.0
        while d < L - 5.0:
            x, y = a[0] + ux * d - uy * side * (hw - 0.7), a[1] + uy * d + ux * side * (hw - 0.7)
            sc.both("SM_LanternPost_Tall", x, y, yaw=face + (0.0 if side > 0 else 180.0), r=0.8)
            side = -side
            d += 9.0
        # the fence: on the leg's downhill edge (to the left of one going down the first and the third, to the right on the second)
        low = 1.0 if name in ("road0a", "road0c") else -1.0
        d = 5.0
        while d < L - 6.0:
            x, y = a[0] + ux * d - uy * low * (hw - 0.3), a[1] + uy * d + ux * low * (hw - 0.3)
            sc.add("SM_Fence_Straight", x, y, face, group="plants")          # (a piece runs 2 m along its own +X from its post)
            sc.add("SM_Fence_Straight", -x, y, 180.0 - face, group="plants")
            d += 2.0
    banner(_HEAD[0] + 7.6, _HEAD[1] + 1.5, 0.0)
    banner(_HEAD[0] - 7.6, _HEAD[1] + 1.5, 0.0)
    banner(_FOOT[0] - 8.6, _FOOT[1] + 1.2, 0.0)
    banner(_FOOT[0] + 8.6, _FOOT[1] + 1.2, 0.0)

    # ---- the forest of the hillsides (and the peaks' few trees): where nobody goes. Instances of the level's AVLForest
    count = dict(A=0, B=0, C=0, D=0)
    sc.wild_trees = 0
    for (x, y, z, kind, scale) in forest_spots(G, s):
        if tree_blocked(x, y, kind, scale):
            continue
        sc.tree(kind, x, y, float(rng.integers(0, 4)) * 90.0, scale, "wild", z)
        count[kind] += 1
        sc.wild_trees += 1
    # a tree or two on the bigger islets' crowns
    for (ix, iy, r) in ISLETS:
        if r < 6.0:
            continue
        got = 0
        for _ in range(60):
            x, y = ix + rng.uniform(-r, r) * 0.6, iy + rng.uniform(-r, r) * 0.6
            i, j = cell(x, y)
            if s[i, j] == GRASS and level(x, y, 3) and not sc.solid.hits(x, y, 1.6, 0.5):
                sc.tree("D" if got else "C", x, y, float(rng.integers(0, 4)) * 90.0, float(rng.uniform(0.8, 1.0)), "wild", float(h[i, j]))
                count["D" if got else "C"] += 1
                got += 1
                if got >= (3 if r > 8.0 else 2):
                    break

    # ---- trees where people go: groves on the plateaus (thickest by their rims, some inland, none where the first
    # buildings of a base go: round the castle and the plaza) and round the island's shore; none in or against a
    # building, none by a road. The same number on each isle, each isle's own places.
    near_trees = []
    dl, di = G["dl"], G["di"]

    def lone(n, where, kinds, gap=7.0, sign=0):
        got, tries = 0, 0
        while got < n and tries < 60000:
            tries += 1
            x, y = rng.uniform(-HALF + 5, HALF - 5, 2)
            if (sign and x * sign < 0.5) or not where(x, y):
                continue
            kind = str(rng.choice(kinds))
            rad = {"A": 1.6, "B": 1.5, "C": 1.1, "D": 0.7}[kind]
            scale = float(rng.uniform(0.85, 1.1))
            if not free(x, y, rad + 0.6, 3.0) or tree_blocked(x, y, kind, scale) or any(math.hypot(x - ax, y - ay) < 9.0 for (ax, ay) in APRONS):
                continue
            if any(math.hypot(x - a, y - b) < gap for (a, b) in near_trees):
                continue
            sc.tree(kind, x, y, float(rng.integers(0, 4)) * 90.0, scale, "forest")
            near_trees.append((x, y))
            count[kind] += 1
            got += 1

    def top(x, y):                                      # a plateau's top
        i, j = cell(x, y)
        return dl[i, j] > 0 and G["dp"][i, j] > 4.0

    def rim0(x, y):                                     # ... its outer ring
        i, j = cell(x, y)
        return top(x, y) and (dl[i, j] < 26.0 or G["dp"][i, j] < 14.0)

    def yard(x, y):                                     # ... the ground the first buildings go on
        return math.hypot(abs(x) + PLAZA0[0], y - PLAZA0[1]) < 46.0

    def shore(x, y):                                    # the island's outer ring (clear of the beach's own ground)
        i, j = cell(x, y)
        return 7.0 < di[i, j] < 17.0

    def clump(x, y, level_=0.5, seed=811):              # ... in clumps
        return noise2(np.array(x), np.array(y), 26.0, seed) > level_

    for sign in (-1, 1):
        lone(26, lambda x, y: rim0(x, y) and clump(x, y, 0.42), ["D", "D", "D", "C"], gap=4.5, sign=sign)
        lone(16, lambda x, y: top(x, y) and not rim0(x, y) and not yard(x, y) and clump(x, y, 0.56, 823), ["D", "D", "C", "C"], gap=5.0, sign=sign)
    lone(16, lambda x, y: shore(x, y) and clump(x, y), ["D", "D", "C"], gap=5.0)
    sc.cleared = 0

    # ---- undergrowth and rocks where people go
    def scatter(n, meshes, r, group, gap, scale=(0.9, 1.15), where=None, solid=False):
        placed, t = [], 0
        while len(placed) < n and t < n * 200:
            t += 1
            x, y = rng.uniform(-HALF + 3, HALF - 3, 2)
            if where and not where(x, y):
                continue
            if not free(x, y, r, 0.3) or any(math.hypot(x - a, y - b) < gap for a, b in placed[-300:]):
                continue
            placed.append((x, y))
            yaw = float(rng.uniform(0, 360)) if group != "rocks" else float(rng.integers(0, 4)) * 90.0
            sc.add(str(rng.choice(meshes)), x, y, yaw, float(rng.uniform(*scale)), group=group, r=r if solid else None)

    def edge(x, y):                                     # rocks and bushes keep to the edges of the open ground
        return rim0(x, y) or shore(x, y)

    scatter(60, ["SM_Rock_A", "SM_Rock_B", "SM_Rock_B", "SM_Rock_C", "SM_Rock_C", "SM_Rock_D", "SM_Rock_E"], 1.5, "rocks", 6.0, scale=(0.7, 1.0), solid=True, where=edge)
    scatter(420, ["SM_Bush_A", "SM_Bush_A", "SM_Bush_B", "SM_Bush_B", "SM_Bush_C"], 0.8, "plants", 2.2, scale=(0.8, 1.25), where=edge)
    scatter(1800, ["SM_Flowers_A", "SM_Flowers_B", "SM_Flowers_C", "SM_Flowers_D"], 0.3, "plants", 1.0)
    scatter(4400, ["SM_GrassTuft_A", "SM_GrassTuft_B", "SM_GrassTuft_C", "SM_GrassTuft_C"], 0.3, "plants", 0.6, scale=(0.9, 1.5))

    # ---- bushes along the forest's edge and on the road's verges, where it shows
    edge_band = dilate(G["region"], 28) & ~dilate(G["region"], 6) & wild & G["land"] & ~R["mountain"] & ~R["flank"] & ~R["tor"] & (s == GRASS) & (G["dl"] > 0)
    k = 0
    for _ in range(90000):
        if k >= 560:
            break
        x, y = rng.uniform(-HALF + 3, HALF - 3, 2)
        i, j = cell(x, y)
        if edge_band[i, j] and level(x, y, 3) and not sc.solid.hits(x, y, 0.8, 1.0):
            sc.add(str(rng.choice(["SM_Bush_A", "SM_Bush_B", "SM_Bush_C"])), x, y, float(rng.uniform(0, 360)), float(rng.uniform(0.9, 1.4)), group="plants")
            k += 1
    sc.tree_counts = dict(count)
    return sc


# ---------------------------------------------------------------------------------------------------- the routes

def walk_map(G):
    """The ground on 50 cm cells, as the game's path grid sees it (without trees): where a unit can stand, and its
    height there."""
    hz = G["hazard"]
    H = hz[0::2, 0::2] | hz[1::2, 0::2] | hz[0::2, 1::2] | hz[1::2, 1::2]
    X, Y = G["X"][0::2, 0::2] + CELL / 2, G["Y"][0::2, 0::2] + CELL / 2
    blocked = H.copy()
    for k in BUILD:
        blocked |= in_rect(X, Y, footprint(k, 0.25)[:4])
    hh = np.maximum(np.maximum(G["top"][0::2, 0::2], G["top"][1::2, 0::2]), np.maximum(G["top"][0::2, 1::2], G["top"][1::2, 1::2]))
    dk = G["deck"][0::2, 0::2] | G["deck"][1::2, 1::2]                        # the piers' planks
    hh = np.where(dk, DOCK_Z, hh)
    wet = (hh < SEA) & ~dk
    return ~blocked & ~wet, hh, X, Y


def check(G, verbose=False):
    """Walking distances (metres, shortest routes over the ground) from each castle's door to its mine, towers, quay
    and pier head, and on the island from the stone circle to the mines and the beaches; and the proof that the three
    lands are apart: no route from a castle to the island or to the other castle. None without scipy."""
    try:
        from scipy.sparse import coo_matrix
        from scipy.sparse.csgraph import dijkstra
    except Exception:
        return None
    ok, hh, X, Y = walk_map(G)
    n = ok.shape[0]
    idx = np.arange(n * n).reshape(n, n)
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
        (dx, dy), _yaw = pt["dock"]
        pts["quay" + t] = ((pt["quay"][0] + pt["quay"][2]) / 2.0, PORT_Y - 8.0)
        pts["pier" + t] = (dx, dy - 11.0)
    pts.update(head0=_HEAD, head1=mx(_HEAD), turn0a=_L1B, turn0b=_L2B, turn1a=mx(_L1B), turn1b=mx(_L2B), henge=(HENGE[0], HENGE[1] - 4.0),
               beach_w=(-62.0, 6.0), beach_e=(62.0, 6.0), beach_n=(0.0, 52.0), beach_s=(0.0, -52.0))
    nodes = {k: node(v) for k, v in pts.items()}
    src = [nodes["castle0"], nodes["castle1"], nodes["henge"]]
    D = dijkstra(graph, directed=False, indices=src)

    def d(t, k):
        if nodes[k] is None:
            return None
        v = float(D[t, nodes[k]])
        return None if not math.isfinite(v) else round(v, 1)

    rep = dict(player={k: d(0, k) for k in ("mine0", "tower0", "tower0b", "farm0a", "farm0b", "head0", "turn0a", "turn0b", "quay0", "pier0", "henge", "castle1")},
               enemy={k: d(1, k) for k in ("mine1", "tower1", "tower1b", "farm1a", "farm1b", "head1", "turn1a", "turn1b", "quay1", "pier1", "henge", "castle0")},
               island={k: d(2, k) for k in ("mine_c", "beach_w", "beach_e", "beach_n", "beach_s", "castle0")},
               note="metres walked by the shortest route over the ground (50 cm cells, steps of at most 50 cm, no hazard, no building; trees not "
                    "counted). player / enemy: from the castle's door; island: from the stone circle. None: no way (the sea)")
    d0 = D[0].reshape(n, n)
    d1 = D[1].reshape(n, n)
    d2 = D[2].reshape(n, n)
    rep["ground_m2"] = dict(plateau_top_player=int(G["R"]["tops"]["isle0"].sum() * CELL * CELL), plateau_top_enemy=int(G["R"]["tops"]["isle1"].sum() * CELL * CELL),
                            island=int(G["R"]["basin"].sum() * CELL * CELL), walkable_player=int((ok & np.isfinite(d0)).sum() * 0.25),
                            walkable_enemy=int((ok & np.isfinite(d1)).sum() * 0.25), walkable_island=int((ok & np.isfinite(d2)).sum() * 0.25))
    if verbose:
        for k in ("player", "enemy", "island", "ground_m2"):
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
        e = dict(key=key, kind=KIND[mesh], mesh=mesh, team=team, pos=[x, y, z], yaw=yaw, footprint=[round(v, 3) for v in f[:4]],
                 pos_ue=ue((x, y, z)), yaw_ue=-yaw)
        gx, gy = GATE[key]
        e["gate"] = [gx, gy, round(ground(h, gx, gy), 3)]
        e["gate_ue"] = ue(e["gate"])
        return e

    def point(p):
        q = [p[0], p[1], round(ground(h, p[0], p[1]), 3)]
        return dict(pos=q, pos_ue=ue(q))

    out = {}
    for team, plaza, start, rally, port in ((0, PLAZA0, SPAWN, RALLY0, PORTS[0]), (1, PLAZA1, START1, RALLY1, PORTS[1])):
        b = [entry(k) for k in BUILD if BUILD[k][5] == team]
        q = port["quay"]
        out[str(team)] = dict(name="player" if team == 0 else "enemy", castle=next(e for e in b if e["kind"] == "Castle"),
                              buildings=b, start=dict(point(start), yaw=start[2], yaw_ue=-start[2]), rally=point(rally), plaza=point(plaza),
                              harbour=point(((q[0] + q[2]) / 2.0, PORT_Y - 7.0)))
    out["neutral"] = dict(buildings=[entry(k) for k in BUILD if BUILD[k][5] == "Neutral"])
    out["axes"] = "pos: metres, +X east, +Y north, +Z up, yaw counter-clockwise from above (fronts face -Y at yaw 0). " \
                  "pos_ue / yaw_ue: Unreal centimetres (x, -y, z) and degrees (-yaw)."
    out["tags"] = "every building actor: Selectable, Name:<kind>, Team:0|1|Neutral. Markers (TargetPoint actors): TeamStart:0, TeamStart:1, " \
                  "Rally:0, Rally:1, Henge, HarbourW, HarbourE, BeachW, BeachE, and Landmass on each of the three lands."
    return out


def buildable_areas():
    """The named level grounds, for whoever places buildings."""
    out = [dict(name="isle0", team=0, z=PLATEAU_Z, polygon=[list(p) for p in COAST0 if p[1] > _HEAD[1]], kind="top"),
           dict(name="isle1", team=1, z=PLATEAU_Z, polygon=[list(p) for p in COAST1 if p[1] > _HEAD[1]], kind="top")]
    out += [dict(name=n, team="Neutral", z=ISLE_Z, centre=[x, y], radii=[rx, ry], kind="build") for (n, x, y, rx, ry) in PADS]
    return out


def _sky():
    """Clouds (x, y, z, half sizes) and flocks of birds (x, y, z, the loop's radius): puffs round the two peaks, banks
    beyond the edges, flocks over the island, the bases and the harbours. The same sky at (x, y) and (-x, y)."""
    clouds = []
    for k, (x, y, z) in enumerate(((-262.0, 200.0, 74.0), (-214.0, 226.0, 82.0), (-268.0, 96.0, 78.0), (-40.0, 236.0, 70.0), (-96.0, -232.0, 66.0))):
        sz = (9.0 + 3.0 * (k % 3), 7.0 + 2.0 * (k % 2), 4.5)
        clouds += [(x, y, z) + sz, (-x, y, z) + sz]
    for k in range(10):                                                     # banks beyond the edges
        a = 2 * math.pi * (k + 0.5) / 10
        r = 400.0 + 30.0 * (k % 5) / 4.0
        clouds.append((round(r * math.cos(a), 1), round(r * math.sin(a), 1), 56.0 + 7.0 * (k % 5), 26.0, 18.0, 8.0))
    flocks = [(0.0, 10.0, 46.0, 60.0), (-196.0, 110.0, 62.0, 70.0), (196.0, 110.0, 62.0, 70.0), (-206.0, -150.0, 40.0, 50.0), (206.0, -150.0, 40.0, 50.0)]
    return dict(clouds=clouds, flocks=flocks, birds_per_flock=6)


def build(write=True, verbose=False):
    G = heights()
    s = surface(G)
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
    wood_m2 = float((G["wild"] & G["land"] & ~G["R"]["mountain"] & ~G["R"]["flank"] & ~G["R"]["tor"] & (G["dl"] > 0)).sum()) * CELL * CELL
    layout = dict(
        name=TITLE, map=LEVEL,
        camera=dict(pos=list(C.POS), target=list(C.TARGET), hfov=C.HFOV, az=C.AZ, el=C.EL, width=C.W, height=C.H),
        terrain=dict(cell=CELL, half=HALF, zmin=ZMIN, top=TOP, sea=SEA, seabed=SEABED, water=WAT, surfaces=SURF,
                     land_m2=round(land_m2), forest_m2=round(wood_m2), peak_m2=round(float(G["R"]["mountain"].sum()) * CELL * CELL),
                     region_m2=round(float((G["region"] & G["land"]).sum()) * CELL * CELL), island_z=ISLE_Z, plateau_z=PLATEAU_Z),
        spawn=dict(pos=[PLAYER_START[0], PLAYER_START[1], ground(h, PLAYER_START[0], PLAYER_START[1])], yaw=PLAYER_START[2]),
        places=dict(plaza=PLAZA0, plaza1=PLAZA1, glade=HENGE, henge=HENGE, island=(0.0, 0.0),
                    ports=[dict(team=pt["team"], quay=pt["quay"], dock=pt["dock"][0], yaw=pt["dock"][1], ship=pt["ship"]) for pt in PORTS],
                    ramps={r[0]: dict(foot=r[2] if r[1][2] > r[2][2] else r[1], head=r[1] if r[1][2] > r[2][2] else r[2], half_width=r[3]) for r in RAMPS},
                    streams=[STREAM0, [mx(p) for p in STREAM0]], falls=G["R"]["lips"], peaks=PEAKS, islets=ISLETS,
                    **{k: (v[1], v[2]) for k, v in BUILD.items()}),
        gates=GATE,
        teams=tm,
        markers=markers,
        balance=rep,
        buildable=buildable_areas(),
        sky=_sky(),
        trees=dict(count=sc.tree_counts, clear=TREE_CLEAR, margin=BUILD_MARGIN, cleared_at_build=sc.cleared, wild=sc.wild_trees,
                   per_hectare_of_forest=round(sc.wild_trees / max(wood_m2, 1.0) * 1e4),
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
    print("sunderedisles: %d instances, %d kinds, %.2f M faces; trees %s (%d of them in the forest: %d per hectare of it); "
          "land %.0f m2: forest %.0f, peaks %.0f, where people go %.0f; summit %.0f m; no sidecar: %s" % (
              len(sc.items), len(counts), faces / 1e6, sc.tree_counts, sc.wild_trees, layout["trees"]["per_hectare_of_forest"],
              land_m2, wood_m2, layout["terrain"]["peak_m2"], layout["terrain"]["region_m2"], float(G["h"].max()), ", ".join(sorted(sc.missing)) or "none"))
    return layout, G, s


def debug(layout, G, s, path=None):
    """The plan from above (north up), 2 px per metre: surfaces, heights, hazard edge, open ground (paler), buildings, trees."""
    from PIL import Image, ImageDraw
    h = G["h"]
    cols = np.array([(96, 150, 50), (190, 160, 110), (140, 100, 60), (120, 120, 120), (150, 150, 150), (110, 140, 100), (200, 140, 70), (240, 244, 250)], np.uint8)
    shade = 0.62 + 0.02 * np.clip(h, -3, 14) + 0.004 * np.clip(h - 14, 0, 100)
    shade = shade + np.clip((np.roll(h, 2, 0) - np.roll(h, -2, 0)) * -0.05 + (np.roll(h, 2, 1) - np.roll(h, -2, 1)) * 0.05, -0.25, 0.25)
    rgb = cols[s].astype(np.float32) * shade[:, :, None]
    rgb[G["open"] & (s == 0)] *= 1.18
    rgb[G["sea"]] = (40, 90, 160)
    rgb[G["R"]["falls"]] = (200, 235, 255)
    rgb[G["R"]["brook"]] = (90, 160, 230)
    hz = G["hazard"]
    edge = hz & ~(np.roll(hz, 1, 0) & np.roll(hz, -1, 0) & np.roll(hz, 1, 1) & np.roll(hz, -1, 1))
    rgb[edge] = (255, 40, 40)
    sh = np.isfinite(G["sheet"])
    rgb[sh & ~np.roll(sh, 1, 0)] = (255, 255, 0)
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
            elif not it["mesh"].startswith(("SM_Tree", "SM_Grass", "SM_Flowers", "SM_Bush", "SM_Wheat")):
                c = px(x, y)
                dr.rectangle([c[0] - 1.5, c[1] - 1.5, c[0] + 1.5, c[1] + 1.5], fill=(250, 240, 120))
    for k, v in BUILD.items():
        f = footprint(k)
        a, b = px(f[0], f[3]), px(f[2], f[1])
        dr.rectangle([a[0], a[1], b[0], b[1]], outline=(80, 160, 255) if v[5] == 0 else ((255, 80, 80) if v[5] == 1 else (255, 255, 255)), width=3)
        g = px(*GATE[k])
        dr.ellipse([g[0] - 4, g[1] - 4, g[0] + 4, g[1] + 4], fill=(255, 0, 255))
        dr.text((a[0] + 4, a[1] + 4), k, fill=(255, 255, 255))
    for pt in PORTS:
        sx, sy, syaw = pt["ship"]
        c = px(sx, sy)
        dr.rectangle([c[0] - 12.3 / K, c[1] - 4.7 / K, c[0] + 12.3 / K, c[1] + 4.7 / K], outline=(255, 255, 255), width=2)
    path = path or os.path.join(ROOT, "Saved", "sunderedisles_plan.png")
    im.save(path)
    print(path)


if __name__ == "__main__":
    L, G_all, S = build(write="--dry" not in sys.argv, verbose="--check" in sys.argv or "--debug" in sys.argv)
    if "--debug" in sys.argv:
        debug(L, G_all, S)
