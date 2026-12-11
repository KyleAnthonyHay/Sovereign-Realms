#!/usr/bin/env python3
"""Baal-Perazim, the COAST region: the island's whole outline (the massif's sea cliffs too), its beaches, cliffs, the
sea stack and rocks, and everything south of perazim_shared.SEAM: the north meadow, the south plain and their gentle
relief, the river below the gate and its plank bridges, the cherry-blossom peninsula, the headlands, both harbours.
Owned by the `coast` agent; `peaks` never edits this file. The contract: Docs/UE59/PERAZIM.md.

What the plan (perazim_plan.py, the lead's) asks of this module:
    sea_sdf(G)       metres from the waterline on the grid (> 0 on land): the island's outline and the stacks
    relief(G)        the lowland's height over the datum (the plan sets it to 0 in the seam's band)
    shore(G, land)   the land brought down to the sea: cliffs or beaches (the whole coast, the massif's too)
    REACH, PROFILE   the river's reaches from perazim_shared.RIVER_GATE to the sea and the water's level along each
    BRIDGES          the plank bridges (reach, where), PORTS the harbours, PADS level ground, paths(B) the worn tracks
    props(G, add), ecology(G, E)   hooks of the bake (perazim_bake.py)

Phase 2 (11 Dec 2026, the `coast` agent; Docs/UE59/PERAZIM.md, "Coast: status"):
  - the plains are open meadow: no road crosses them (paths(): a short worn stub at each bridge, gate, mine and quay);
  - the relief reads from the RTS camera: scarps (a gentle back, a low rock face), rock outcrops by the coasts, swales;
  - beaches are long arcs of pale sand along the outline (BEACH_RUNS) under a low rock bluff with grassy gaps;
  - the sea stack is a rugged rock of several columns, more rocks stand in the shallows;
  - mines 4 and 5 stand in rock crags (CRAGS) higher than the rock the plan would build over their tunnels;
  - the river runs in a deeper cut with cascades and pools (PROFILE, POOLS);
  - cherry-blossom trees (pzassets_coast.py) on the peninsula, the east coast and the south (BLOSSOM; trees());
  - the harbours: a zig-zag timber boardwalk over each quay to the pier, piles along the quay's wall.
Four things the bake's two hooks cannot say are done by functions the bake may call itself (trees, ground, stones,
sand_texture); while it does not, `ecology` wraps the bake's own functions with them (HOOK_BAKE; "Coast: status").
"""
import math
import os
import sys

import numpy as np
from scipy import ndimage
from scipy.spatial import cKDTree

import perazim_shared as S
from perazim_shared import smooth, noise, fbm, gauss, chaikin, resample

slabs_ = lambda a: np.round(np.asarray(a) / 0.5) * 0.5          # (a ledge's level: whole half metres, so it is one ledge)

try:                                                # (this region's props register themselves with rdassets.get)
    import pzassets_coast as PZC  # noqa: F401
except Exception as _e:                             # (the plan alone needs none of them)
    PZC = None

# ---- the island's outline, clockwise from the massif's south-west corner (x, y). South of the seam it is the concept's
# own coast (traced from the picture: perazim_shared's mapping); round the massif it keeps 15 m and more outside every
# shelf and spur of perazim_peaks.py (the plan checks: `coast clearance`).
COAST = [
    # the massif: west side, north side, east side
    (-146, 108), (-155, 126), (-153, 150), (-144, 180), (-140, 210), (-136, 240), (-128, 268), (-114, 296), (-88, 318), (-50, 332), (-10, 338), (30, 338),
    (70, 328), (102, 320), (132, 306), (160, 286), (184, 262), (204, 238), (220, 210), (232, 180), (244, 150), (256, 124), (258, 102), (250, 84),
    # the east coast: rock, a small beach, the east cove
    (224, 74), (210, 70), (198, 66), (202, 59), (213, 51), (220, 41), (211, 32), (198, 28), (200, 16), (200, 3), (204, -10), (209, -22), (203, -34), (195, -45), (184, -54),
    (173, -62), (162, -68), (150, -74), (137, -79), (127, -86), (118, -96), (110, -107), (106, -120), (116, -129), (128, -131), (139, -125), (150, -121), (160, -111),
    (171, -113), (179, -107), (187, -113), (193, -122), (203, -131), (209, -143), (221, -150), (233, -155), (240, -166),
    # the south-east headland's long beach, the bay
    (231, -176), (218, -180), (205, -184), (194, -190), (185, -200), (175, -209), (168, -220), (159, -230), (148, -238), (139, -248), (128, -255), (115, -260), (102, -262),
    (88, -262), (75, -260), (62, -257), (50, -251), (40, -247),
    # player two's headland (11 Dec, the tableland: the little creek at the bay's west end is gone, the pier's road comes down there)
    (42, -263), (39, -275), (33, -286), (26, -296), (16, -304), (4, -310), (-11, -314), (-22, -309), (-32, -306), (-43, -300), (-57, -299), (-69, -295),
    (-82, -292), (-95, -287), (-105, -278), (-111, -266), (-110, -253), (-105, -241), (-107, -227), (-112, -215),
    # the south-west: the cove, the wooded head under the peninsula
    (-124, -209), (-137, -207), (-150, -210), (-163, -209), (-176, -209), (-188, -203), (-190, -191), (-188, -180), (-190, -168), (-186, -158), (-186, -150),
    # the cherry-blossom peninsula (the river's two arms cut it off: the plank bridges)
    (-194, -143), (-203, -137), (-215, -134), (-228, -130), (-236, -120), (-241, -107), (-241, -94), (-232, -84), (-224, -73), (-216, -62), (-205, -55), (-196, -49), (-192, -40),
    # the north meadow's west beach, player one's harbour
    (-196, -34), (-206, -33), (-216, -28), (-224, -18), (-228, -5), (-224, 8), (-216, 19), (-205, 28), (-195, 38), (-196, 50), (-170, 58), (-146, 62), (-138, 74),
    (-137, 90), (-138, 102),
]
# ---- beaches: long arcs of sand ALONG the outline (the concept's: pale sand in clean arcs, not round spots). A run is
# the outline from the vertex nearest its first point clockwise to the vertex nearest its second; everywhere else the
# coast is a rock cliff. Behind the sand stands a low rock bluff (the concept's brown rocky band between the grass and
# the sand), open in grassy gaps where a unit walks down to the beach.
BEACH_RUNS = [
    ((224, 74), (213, 51)),                        # under the east mountain
    ((200, 16), (128, -131)),                      # the east coast and the east cove's west and south shore
    ((231, -176), (40, -247)),                     # the south-east headland's long beach and the bay, to the pier's landing
    ((33, -286), (-150, -210)),                    # player two's headland from the pier's landing round its south and west side, the south-west cove
    ((-194, -143), (-224, -73)),                   # the peninsula's south and west
    ((-206, -33), (-138, 102)),                    # the north meadow's west beach (player one's harbour stands in it)
]
BEACH_REACH = 44.0                                 # m inland of the outline that a run shapes
BEACH_SLOPE = 0.085                                # the sand's rise a metre
SAND_W = (13.0, 21.0)                              # the sand's width from the water (it wanders between the two)
BLUFF_H = (3.75, 6.0)                              # the rock bluff behind it (never higher than the plain it ends)
BLUFF_RUN = 22.0                                   # behind the bluff's brink the land comes up to the plain over this
# the gaps: where a beach has no bluff behind it, the sand running up into a grassy dune slope: a unit's way down to the
# beach and a landing's way up (x, y, radius). The harbours' strands are gaps too.
# (11 Dec 2026, the tableland: no gap anywhere along its coast. The seven that were there are gone; the east cove's is
# moved north onto the plain's side of the escarpment)
GAPS = [(200, -10, 15), (152, -72, 15), (117, -97, 12), (-238, -100, 13), (-212, -134, 11), (-226, -8, 15), (-204, 30, 13)]
DUNE = (0.75, 30.0)                                # a gap: the land comes up from 0.75 x the sand's width over 30 m
CLIFF_W = (4.5, 10.0)                              # m from the waterline to a cliff's brink (it wanders between the two)
# the sea stack and the rocks in the shallows (x, y, radius, height). A radius of 8 m and more is a STACK of several
# columns (rugged: stacks()); the others are single rocks.
STACKS = [(-190.0, 162.0, 13.0, 21.0), (-170.0, 140.0, 3.5, 3.5), (-176.0, 184.0, 4.0, 4.5), (-162.0, 138.0, 2.5, 3.0), (-206.0, 144.0, 3.0, 3.0),
          (-208.0, 176.0, 2.5, 2.8), (-184.0, 137.0, 2.0, 2.8), (-158.0, 152.0, 2.2, 3.2), (-209.0, 112.0, 3.0, 3.4), (-214.0, 82.0, 2.4, 2.8),
          (-146.0, -236.0, 4.0, 3.5), (-160.0, -256.0, 5.0, 4.2), (-136.0, -262.0, 3.5, 3.0), (-176.0, -226.0, 3.0, 3.0), (-126.0, -290.0, 4.0, 3.2),
          (-200.0, -222.0, 3.0, 3.6), (-186.0, -246.0, 2.4, 2.8), (-150.0, -280.0, 2.6, 3.0), (-212.0, -196.0, 2.6, 3.0), (-168.0, -240.0, 2.0, 2.8),
          (232.0, 44.0, 4.0, 3.4), (226.0, 12.0, 3.0, 3.0), (236.0, -120.0, 4.0, 3.4), (8.0, -328.0, 3.0, 2.8),
          (238.0, 72.0, 3.0, 3.2), (226.0, -40.0, 2.6, 3.0), (214.0, -78.0, 3.2, 3.4), (156.0, -98.0, 2.2, 2.8), (250.0, -150.0, 2.6, 3.0),
          (-258.0, -112.0, 3.0, 3.2), (-250.0, -70.0, 2.4, 2.8), (-246.0, 2.0, 2.6, 3.0), (186.0, -228.0, 2.6, 2.8), (196.0, -214.0, 3.0, 3.2)]

# (phase 3, the lead: five rocks moved out of the two harbours' water, where a ship lines up for its slip and where
# player two's wharf now stands: Tools/ue/dress_harbours.py lays no slip whose lane is not open water)
# ---- the lowland's relief over the datum (the owner: "not super flat everywhere ... but plenty of room to build").
# A hillside is drawn as turf from far off, so a gentle rise alone does not read from the RTS camera: what reads is a
# low ROCK FACE and the shade it throws. So the relief is of four kinds:
#   KNOLLS    broad gentle rises and hollows (x, y, rx, ry, height; negative: a swale)
#   SCARPS    a rise with a gentle back and a low rock face on one side (x, y, rx, ry, height, the bearing its face
#             looks to: 0 east, 90 north)
#   OUTCROPS  small rock lumps by the coasts (x, y, radius, height)
#   CRAGS     the rock a mine's tunnel is cut into (see crags())
KNOLLS = [
    (-128, -176, 40, 17, 4.5),                     # the wooded ridge above-left of player two (mine 5's crag is its east end)
    (-196, -100, 26, 24, 2.2),                     # the peninsula's swell
    (-60, 38, 44, 30, 2.6), (-100, 62, 30, 20, -1.6), (10, 34, 26, 20, 1.6), (-20, 72, 30, 16, -1.2),
    (150, 24, 34, 30, 2.4), (92, -44, 38, 28, 3.0), (20, -124, 46, 32, 1.8), (-20, -172, 30, 22, -1.6), (62, -198, 36, 25, -1.4),
    (120, -168, 30, 22, 2.2), (-22, -92, 30, 24, 1.6), (70, -96, 26, 18, -1.5), (-150, -8, 26, 18, -1.3), (172, -100, 22, 16, 1.8),
]
SCARPS = [
    # (the faces look south-west to south-east: the RTS camera looks north, so a face that looks south is SEEN, with its
    # shade at its foot at noon; a face that looks north is a line)
    (-142, 16, 30, 20, 3.6, 235.0),                # the north meadow's west rise, its face to the beach
    (-116, -16, 28, 15, 3.0, 265.0),               # over the river's north arm
    (-20, 52, 30, 15, 2.8, 280.0),                 # in the north meadow
    (24, -58, 30, 17, 3.2, 250.0),                 # the south plain's north step
    (170, 26, 24, 26, 4.2, 300.0),                 # the east coast's rock terraces (the concept's outcrops over the east beach)
    (178, -20, 20, 24, 4.4, 285.0),
    (146, -58, 26, 16, 3.8, 300.0),
    (180, -150, 30, 18, 5.0, 280.0),               # the south-east headland's rock
    # ((-64, -120): gone, 11 Dec. It stood where the escarpment's west lobe now is: a rock face across the way up)
    (104, -214, 24, 13, 3.0, 270.0),               # over the bay
    (96, -150, 22, 12, 2.6, 290.0),
]
OUTCROPS = [
    (190, 4, 6.0, 4.1), (198, 44, 5.0, 4.1), (160, -74, 5.5, 3.8), (126, -70, 4.5, 3.4), (188, -44, 4.5, 3.5),
    (204, -160, 6.5, 4.6), (160, -200, 5.0, 3.5), (220, -168, 4.5, 3.8), (136, -226, 4.5, 3.2), (64, -238, 4.0, 3.2),
    (-196, 8, 6.0, 4.1), (-176, -22, 5.0, 3.4), (-160, 40, 5.0, 3.5), (-214, -104, 6.0, 4.3), (-204, -72, 5.0, 3.4), (-176, -130, 5.5, 4.1),
    (-150, -196, 5.0, 4.1), (-92, -218, 4.5, 3.2), (8, -214, 4.0, 3.0), (96, -4, 4.5, 3.2), (-36, -58, 4.0, 3.0), (-104, 24, 4.5, 3.2),
]
# a mine's crag: (mine, half its width across the portal, how far it goes into the hill, its top over the mine's floor).
# The plan builds rock up over a tunnel wherever the land is under floor + 5 .. 8.25 m (a box, where the land is low:
# the lead's note of phase 1); a crag stands over that everywhere the tunnel goes, so nothing is built up.
CRAGS = [("blossom", 20.0, 26.0, 10.75), ("south", 20.0, 27.0, 10.75)]
# ---- THE TABLELAND (11 Dec 2026; the owner: "I want the enemy base to have elevated cliffs so that it can't be flanked as
# easily ... this entire area is what I mean"). The whole south of the island (player two's headland, the pine wood and
# mine 5 west of it, the south-east blossom headland round the east cove) stands S.TABLE_Z over the sea:
#   - along the sea it ends in CLIFFS: on a beach the sand strip is as it was and the rock stands up behind it in a face
#     CLIFF_FACE wide (beds, a ledge half way along some stretches, talus fans at its foot); on a rock coast the land
#     stands to its brink as before, only higher. No gap, no dune: nothing walks up from a beach;
#   - towards the plain it ends in an ESCARPMENT (TABLE: its line from the east cove's head to the river's south arm; it
#     keeps TABLE_RIVER m from the river, whose own banks stay open). The escarpment is a rock face along some
#     stretches and GIVES WAY along others (LOBES): there it is a broad grassy hillside, the way up;
#   - the pier's way comes down to the landing in a DELL (DELLS): a dry valley whose floor is the way, where the sea
#     cliff turns inland and lays back into its sides. The one way up from the south beaches.
# (The owner on the first cut's ways, hollow tracks between cut walls and two straight breaches side by side: "these are
# also looking like cliché stair pathways ... we want natural terrain". So no way here is cut THROUGH anything: each is
# a piece of the land's own shape, as the first draft's spurs are, and no two are alike.)
TABLE = [(104, -122), (84, -110), (56, -101), (24, -104), (-8, -112), (-40, -108), (-70, -98), (-82, -126), (-100, -142), (-140, -154), (-176, -156), (-300, -158), (-300, -400),
         (300, -400), (300, -90), (170, -90), (125, -110)]
TABLE_RIVER = dict(river=26.0, arm_s=16.0)          # (the south arm runs at the foot of the scarp under the pine wood)
SCARP_W = (3.0, 5.5)                               # the escarpment's face where it is a face: its width (m)
# a lobe: the line it lies along (it bends), how far to either side of that line the hillside is whole and where it
# has become the rock face again (the scarp steepens between the two: grass, steep grass, then beds of rock), the
# hillside's length up the fall line, the share of it that lies out on the plain (a big share: a spur that bulges out
# of the upland onto the plain; a small one: a combe that reaches back into the upland), and the worn track on it
# (drawn across the slope in a curve, not up its middle)
LOBES = [dict(name="west", line=[(-28, -62), (-38, -92), (-50, -118), (-54, -150)], half=(18.0, 50.0), run=86.0, out=0.56,
              track=[(-20, -60), (-30, -78), (-48, -96), (-54, -116), (-44, -134), (-34, -150)]),          # the broad spur towards player two's town and mine 5
         dict(name="east", line=[(74, -78), (62, -100), (52, -124), (56, -150)], half=(8.0, 36.0), run=76.0, out=0.2,
              track=[(76, -84), (70, -98), (56, -108), (48, -122), (54, -138), (64, -150)])]              # the combe towards the bay and the south-east headland
CLIFF_FACE = (2.5, 6.5)                            # a sea cliff behind a beach: the face's width
LEDGE = (0.42, 0.6, 3.2)                           # a ledge on it: at this share of its height (.. ..), this wide
TALUS = (0.58, 5.5, 5.0)                           # talus at its foot: the slope, how far out on the sand, how high at most
# a dell: its floor's line from the foot (the landing, the beach's back) to the brow, the level at its foot, where along
# it the floor starts to rise, half the floor's width (it wanders a third either way and opens at the brow). The floor
# rises at perazim_shared.ease's profile. Its sides are the land's: DELL_FOOT of rise a metre over the first DELL_LAP
# m beside the floor (a concave footslope), then steeper the deeper the dell is cut (DELL_SIDE: grass where it is
# shallow, the sea cliff's rock at its mouth), never the same on both sides
DELLS = [dict(name="pier", pts=[(33, -264), (27, -250), (22, -233), (24, -215), (20, -199), (10, -187), (-2, -179), (-14, -175)], z0=1.0, start=18.0, half=11.0)]
DELL_FOOT, DELL_LAP, DELL_SIDE = 0.22, 7.0, (0.45, 2.6)
ROLL = (1.3, 0.5)                                  # the rolling of the plains: metres of the long (150 m) and the short (45 m) swell
# calm ground for building: the relief is taken down to a fifth within these (cx, cy, hx, hy)
FLATS = [(40.0, -130.0, 56.0, 40.0), (-70.0, 0.0, 66.0, 40.0), (130.0, -20.0, 30.0, 36.0), (80.0, -215.0, 40.0, 22.0)]


class Width:
    """A reach's width as the plan takes it (`w * <the plan's own wander along the reach>`): the base width, and POOLS
    where the channel opens out (the fraction of the reach's length, how many times the width, the pool's length as a
    fraction). The concept's river: a narrow cut that opens into small pools under its cascades."""

    def __init__(self, base, pools=()):
        self.base, self.pools = float(base), tuple(pools)

    def __mul__(self, other):
        a = np.asarray(other, np.float64)
        if a.ndim == 0:
            return self.base * float(a)
        f = np.linspace(0.0, 1.0, len(a))
        k = np.ones(len(a))
        for (at, times, span) in self.pools:
            k = np.maximum(k, 1.0 + (times - 1.0) * (1.0 - smooth(np.abs(f - at), span * 0.35, span)))
        return self.base * k * (0.7 + 0.3 * a)                       # (the plan's wander, calmer: a cut channel keeps its width)

    __rmul__ = __mul__

    def __float__(self):
        return self.base


# ---- the river below the gate: the main river to where it parts, and the two arms round the peninsula to the sea.
# The concept: a channel cut into the plain between rock banks, cascades and pools right under the great fall, then long
# reaches with a low fall now and then. So the water drops early (8.0 to 6.25 m in the first eighth, in three cascades
# with a pool under each), and the plain stands 2.5 to 3.5 m over it from there on: the plank bridges cross a cut.
REACH = dict(
    river=dict(pts=[S.RIVER_GATE, (68, 94), (54, 82), (58, 68), (78, 58), (100, 50), (110, 38), (100, 26), (82, 22), (70, 10), (54, 0), (40, -12), (24, -27), (4, -22), (-16, -16),
                    (-34, -26), (-48, -42), (-62, -54), (-76, -52)],
               w=Width(2.9, ((0.065, 1.9, 0.03), (0.17, 1.8, 0.03), (0.35, 1.7, 0.028), (0.5, 1.6, 0.026), (0.68, 1.6, 0.026), (0.88, 1.6, 0.026))), depth=1.0),
    arm_n=dict(pts=[(-76, -52), (-92, -46), (-112, -40), (-126, -34), (-140, -38), (-158, -46), (-176, -40), (-196, -44), (-240, -48)], w=Width(2.8, ((0.23, 1.6, 0.05), (0.56, 1.5, 0.04))), depth=1.0),
    arm_s=dict(pts=[(-76, -52), (-84, -66), (-92, -86), (-94, -104), (-102, -122), (-116, -138), (-138, -148), (-172, -150), (-196, -150), (-240, -154)],
               w=Width(2.8, ((0.31, 1.6, 0.04), (0.45, 1.5, 0.035))), depth=1.0),
)
PROFILE = dict(river=[(0.0, S.RIVER_GATE_Z), (0.04, 8.0), (0.05, 7.0), (0.14, 7.0), (0.15, 6.25), (0.32, 6.25), (0.33, 5.5), (0.47, 5.5), (0.48, 5.0), (0.65, 5.0),
                      (0.66, 4.5), (0.85, 4.5), (0.86, 4.0), (1.0, 4.0)],
               arm_n=[(0.0, 4.0), (0.19, 4.0), (0.2, 3.0), (0.52, 3.0), (0.53, 2.0), (0.63, 2.0), (0.64, 1.0), (0.73, 1.0), (0.74, 0.0), (1.0, 0.0)],
               arm_s=[(0.0, 4.0), (0.27, 4.0), (0.28, 3.0), (0.41, 3.0), (0.42, 2.0), (0.53, 2.0), (0.54, 1.0), (0.64, 1.0), (0.65, 0.0), (1.0, 0.0)])
# how much of the river runs in a cut channel (rock banks a unit does not climb); the rest has banks laid back (fords)
# (11 Dec 2026, the owner: "all streams that are not the ocean should not have walls around them on this map": none. It was
# 0.84 in phase 2, 0.6 in phase 1. Every bank is laid back and walked; the river is waded from bank to bank)
CUT_SHARE = 0.0
# the plank bridges: name -> (reach, where it crosses, its length, the deck over the water)
BRIDGES = dict(mid=("river", (40.0, -12.0), 13.0, 2.5), ford=("river", (-2.0, -21.0), 12.0, 2.5), pen_n=("arm_n", (-140.0, -38.0), 12.0, 2.75), pen_s=("arm_s", (-92.0, -86.0), 12.0, 2.25))

# ---- the harbours (highcliff_plan.port: origin = the middle of the quay's landward side, the pier's turn, the mirror)
PORT0 = dict(origin=(-170.0, 52.0), yaw=180.0, flip=1.0)       # player one: the west beach under its mountain, by the sea stack
PORT1 = dict(origin=(28.0, -273.0), yaw=90.0, flip=1.0)        # player two: the landing of the south headland's zig-zag pier (phase 3: perazim_plan.PIER1, the lead's; this is its strand's middle)
STRAND = 0.18                                      # the land comes down to a quay no steeper than this (m a metre)

PADS = dict(
    town1=(-42.0, -240.0, 40.0, 28.0, S.TOWN1_Z, 8.0),           # player two's building ground, on the tableland (its edges 8 m and more behind the cliffs' brink)
)

# ---- what grows where (ecology(), trees()). The concept: the plains are OPEN; trees stand at their edges.
# cherry blossom: (x, y, rx, ry, how thick the wood 0..1)
BLOSSOM = [(-204, -86, 32, 34, 0.9), (-166, -112, 22, 20, 0.7), (-160, -66, 20, 14, 0.5),          # the west peninsula
           (122, -60, 26, 20, 0.7), (150, -92, 20, 16, 0.6), (96, -84, 16, 20, 0.5),                # the east cove
           (176, -126, 28, 14, 0.7), (150, -176, 24, 16, 0.5), (206, -176, 18, 12, 0.5),            # the south-east headland
           (72, -228, 34, 14, 0.7), (14, -268, 14, 22, 0.75), (-4, -214, 16, 12, 0.5)]              # the south: over the bay, by the pier
# pine woods: (x, y, rx, ry, how thick)
PINES = [(-128, -172, 50, 24, 0.9), (-96, 84, 28, 16, 0.85), (-176, 26, 22, 30, 0.75), (-150, 80, 18, 16, 0.6), (190, 44, 18, 30, 0.6),
         (176, 74, 22, 12, 0.6), (-92, -128, 12, 16, 0.5), (60, 52, 12, 10, 0.5), (112, 14, 10, 12, 0.45)]
# round broadleaf groves at the meadows' edges: (x, y, rx, ry, how thick)
GROVES = [(-20, 96, 26, 10, 0.6), (30, 86, 14, 12, 0.5), (118, 78, 22, 12, 0.6), (-128, 40, 14, 18, 0.4), (-30, -42, 22, 9, 0.5), (60, -26, 16, 9, 0.45),
          (150, -8, 14, 22, 0.45), (-70, -204, 16, 12, 0.5), (170, -168, 16, 12, 0.4), (-150, -60, 16, 10, 0.4)]
OPEN = 0.07                                        # of the bake's own groves on the open plain, this share stays (a lone tree)
BLOSSOM_KINDS = ("SM_RD_Blossom_A_Trunk", "SM_RD_Blossom_B_Trunk", "SM_RD_Blossom_C_Trunk")
SAND_TINT = (186.0, 152.0, 94.0)                  # the beaches' sand: the mean colour of the path layer's texture (sand_texture)
TONE = (0.4, 0.3, 0.3)                             # the relief's tone in the ground's masks: shade on the far side, lush in the swales, warm to the sun
HOOK_BAKE = True                                   # ecology() wraps the bake's place_trees, layers and path_texture (see _hook)


def paths(B):
    """The worn tracks of the lowland: [(name, nodes)]. B: the bridges' ends (a: the north or west end, b: the other).
    The concept's meadows are unbroken: NO road crosses a plain. What is left is the ground worn where everybody must
    pass: a short winding stub at each bridge's end, at each gate of the mountain, before each mine, and at the quays."""
    def stub(p, q, bend=0.13, n=1.0):
        """From p towards q, a short S: two inner nodes off the straight line, to either side."""
        (px, py), (qx, qy) = p, q
        dx, dy = qx - px, qy - py
        L = math.hypot(dx, dy)
        nx, ny = -dy / L, dx / L
        return [p, (px + dx * 0.36 + nx * L * bend * n, py + dy * 0.36 + ny * L * bend * n), (px + dx * 0.72 - nx * L * bend * 0.6 * n, py + dy * 0.72 - ny * L * bend * 0.6 * n), q]

    out = [
        ("mid_n", stub(B["mid"]["a"], (48, 6), 0.12)), ("mid_s", stub(B["mid"]["b"], (30, -32), 0.12, -1)),
        ("ford_n", stub(B["ford"]["a"], (-8, -2), 0.12, -1)), ("ford_s", stub(B["ford"]["b"], (2, -40), 0.12)),
        ("pen_n_in", stub(B["pen_n"]["b"], (-146, -56), 0.12)), ("pen_n_out", stub(B["pen_n"]["a"], (-134, -20), 0.12, -1)),
        ("pen_s_in", stub(B["pen_s"]["a"], (-110, -90), 0.12)), ("pen_s_out", stub(B["pen_s"]["b"], (-74, -90), 0.12, -1)),
        ("gate_w", [(-112, 112), S.GATE_W, (-107, 97), (-100, 92)]),
        ("gate_m", [(50, 119), S.GATE_M, (37, 102), (39, 95)]),
        ("gate_e", [S.GATE_E, (213, 81), (206, 77)]),
        ("harbour0", stub((-166, 58), (-154, 68), 0.12)),
    ]
    # (11 Dec, the tableland: a worn line up each ascent and down the pier's road, so the ways read from the RTS camera)
    for lb in LOBES:
        out.append(("lobe_" + lb["name"], [tuple(p) for p in lb["track"]]))
    for rd in DELLS:
        q = rd["pts"]
        # (the track wanders from side to side of the dell's floor)
        out.append(("dell_" + rd["name"], [q[0]] + [(q[k][0] + (4.0 if k % 2 else -4.0), q[k][1] + (2.0 if k % 2 else -2.0)) for k in range(1, len(q) - 1)] + [q[-1]]))
    return out


# ------------------------------------------------------------------ the outline and the rocks in the sea
def _columns(k, r):
    """A stack's columns: (dx, dy, radius, height as a share): the main tower, a shoulder, a low skirt, a leaning rock."""
    g = np.random.default_rng(700 + k)
    a0 = g.uniform(0, 2 * math.pi)
    cols = [(0.0, 0.0, 0.62 * r, 1.0)]
    for (dist, rad, hh) in ((0.42, 0.5, 0.72), (0.5, 0.42, 0.46), (0.62, 0.36, 0.24), (0.3, 0.34, 0.88)):
        a0 += g.uniform(1.2, 2.2)
        cols.append((math.cos(a0) * dist * r, math.sin(a0) * dist * r, rad * r, hh))
    return cols


def _stack_outline(X, Y, k, cx, cy, r):
    """Metres inside a rock's waterline (> 0 inside)."""
    d = np.hypot(X - cx, Y - cy)
    if r < 8.0:
        return r * S.lobe(np.arctan2(Y - cy, X - cx), 40 + k, (0.14, 0.1, 0.07)) - d
    out = np.full(X.shape, -1e3)
    for i, (dx, dy, rr, hh) in enumerate(_columns(k, r)):
        dd = np.hypot(X - cx - dx, Y - cy - dy)
        out = np.maximum(out, (rr + 1.6) * S.lobe(np.arctan2(Y - cy - dy, X - cx - dx), 340 + 7 * k + i, (0.16, 0.12, 0.08)) - dd)
    return out


def sea_sdf(G):
    """Metres from the waterline (> 0 on land): the island and the stacks."""
    X, Y = G["X"], G["Y"]
    sd = S.poly_sdf(COAST, 2) + 3.0 * (fbm(X, Y, 30.0, 951, 2) - 0.5) * 2.0
    for k, (cx, cy, r, hh) in enumerate(STACKS):
        m = np.hypot(X - cx, Y - cy) < r * 2.0 + 4.0
        sd = np.where(m, np.maximum(sd, _stack_outline(X, Y, k, cx, cy, r)), sd)
    return sd


def stacks(G, sd):
    """The stacks' own height (m over the sea; 0 elsewhere). The sea stack (the concept's rugged rock west of the
    massif) is several rock columns of different heights standing together, each with a nearly level, broken top and
    sheer sides, on a low skirt at the waterline: not a cone. A small rock is one such column."""
    X, Y = G["X"], G["Y"]
    out = np.zeros(X.shape)
    for k, (cx, cy, r, hh) in enumerate(STACKS):
        near = np.hypot(X - cx, Y - cy) < r * 2.0 + 4.0
        if not near.any():
            continue
        if r < 8.0:
            cols = [(0.0, 0.0, r, 1.0)]
        else:
            cols = _columns(k, r)
        top = np.zeros(X.shape)
        for i, (dx, dy, rr, sh) in enumerate(cols):
            th = np.arctan2(Y - cy - dy, X - cx - dx)
            dd = np.hypot(X - cx - dx, Y - cy - dy)
            edge = rr * S.lobe(th, 340 + 7 * k + i if r >= 8.0 else 40 + k, (0.16, 0.12, 0.08) if r >= 8.0 else (0.14, 0.1, 0.07))
            t = np.clip((edge - dd) / max(rr, 1e-3), 0.0, 1.0)
            # (sheer for the first sixth of its radius, then a broken top: a tilt, a dome, lumps)
            tilt = 0.10 * ((X - cx - dx) * math.cos(1.7 * k + i) + (Y - cy - dy) * math.sin(1.7 * k + i)) / max(rr, 1.0)
            crown = 0.86 + 0.14 * smooth(t, 0.15, 0.9) + tilt + 0.10 * (noise(X, Y, 3.2, 45 + k + i) - 0.5) * 2.0
            top = np.maximum(top, np.where(dd < edge, hh * sh * smooth(t, 0.0, 0.16) * crown, 0.0))
        inside = _stack_outline(X, Y, k, cx, cy, r) > 0.0
        skirt = np.where(inside, 0.75 + 0.25 * noise(X, Y, 2.5, 47 + k), 0.0)
        out = np.maximum(out, np.where(near, np.maximum(top, skirt), 0.0))
    return out


# ------------------------------------------------------------------ the lowland's relief
def crags(G):
    """The mines' rock: (the height over the datum's plane is not what matters here) -> the crags' tops in metres over
    the sea, 0 where there is none. In the mine's own frame (u across the portal, v into the hill): a sheer face along
    the portal's line (the yard before it is the plan's), a broken top 9.5 m and more over the mine's floor, steep rock
    sides that come down to the land in 4 to 6 m."""
    X, Y = G["X"], G["Y"]
    out = np.zeros(X.shape)
    for k, (name, hu, hv, top) in enumerate(CRAGS):
        md = S.MINES[name]
        (mx, my), floor = md["pos"], md["floor"]
        (ex, ey), (fx, fy) = S.mine_frame(mx, my, md["yaw"])
        u, v = (X - mx) * ex + (Y - my) * ey, (X - mx) * fx + (Y - my) * fy
        cv = hv * 0.42
        th = np.arctan2((v - cv) / hv, u / hu)
        rho = np.hypot(u / hu, (v - cv) / (hv * 0.62)) / S.lobe(th, 520 + k, (0.2, 0.15, 0.1)) + 0.14 * (fbm(X, Y, 13.0, 541 + k, 2) - 0.5) * 2.0
        body = smooth(1.0 - rho, 0.0, 0.24)                           # (its sides: steep rock)
        wide = smooth(np.abs(u), 4.0, 9.0)
        face = smooth(v, 0.2 + 1.2 * wide, 0.7 + 1.5 * wide)          # (its face: a wall over the portal, laid back a little beside it)
        # the top is no table: the block over the tunnel stands highest; round it a lower shoulder, deeper here and
        # shallower there; the whole leans back a little into the hill and is lumpy
        off = np.maximum(np.abs(u) - (8.5 + 0.6 * np.maximum(v, 0.0)), v - 17.5)
        shoulder = (0.14 + 0.24 * noise(X, Y, 15.0, 551 + k)) * smooth(off, 0.0, 2.5)
        lean = 0.06 * smooth(v, 6.0, hv)
        crown = 1.0 - shoulder - lean + 0.06 * (fbm(X, Y, 7.0, 531 + k, 2) - 0.5) * 2.0 * smooth(np.hypot(u, v), 3.0, 8.0)
        out = np.maximum(out, (floor + top * crown) * body * face)
    return out


def table(G):
    """The tableland (TABLE): -> its weight on the grid, 0 on the plain and 1 on the upland (kept in G["co_table"]).
    Metres inside its line `te` (the polygon, and TABLE_RIVER m and more from the river and its south arm: the stream's own
    banks are open ground); across the line the land rises in a face SCARP_W wide, and at a lobe in an eased
    hillside of its own length, part of it out on the plain: LOBES (the scarp steepens from the hillside to the face over tens
    of metres to either side: grass, steep grass, then rock; nothing is cut and no wall stands beside the way)."""
    if "co_table" in G:
        return G["co_table"]
    X, Y = G["X"], G["Y"]
    te = S.poly_sdf(TABLE, 2)
    for nm in ("river", "arm_s"):
        pts = chaikin([(float(a), float(b)) for a, b in REACH[nm]["pts"]], 2)
        d, _, _ = S.line_d(X, Y, pts)
        te = np.minimum(te, d - TABLE_RIVER[nm])
    te = te + 5.0 * (fbm(X, Y, 38.0, 1101, 2) - 0.5) * 2.0
    te = te + 9.0 * (fbm(X, Y, 95.0, 1105, 2) - 0.5) * 2.0
    wall = SCARP_W[0] + (SCARP_W[1] - SCARP_W[0]) * noise(X, Y, 22.0, 1103)
    run, t0, a = wall, np.zeros(X.shape), np.zeros(X.shape)
    for k, lb in enumerate(LOBES):
        d, _, _ = S.line_d(X, Y, chaikin([(float(p), float(q)) for p, q in lb["line"]], 2))
        d = d * (0.8 + 0.4 * fbm(X, Y, 60.0, 1107 + k, 2))                     # (its edges wander: no two sides alike)
        ak = (1.0 - smooth(d, lb["half"][0], lb["half"][1])) ** 1.5
        run = np.maximum(run, wall + (lb["run"] - wall) * ak)
        t0 = np.minimum(t0, -lb["out"] * lb["run"] * ak)
        a = np.maximum(a, ak)
    tw = S.ease(np.clip((te - t0) / run, 0.0, 1.0))
    G["co_table"], G["co_te"], G["co_ascent"] = tw, te, a
    return tw


def roads(G, h):
    """DELLS: a dry valley down through the sea cliff, from the tableland's brow to the foot (the pier's landing). Its
    floor is broad and level across, follows a bending line at perazim_shared.ease's profile and opens out at the
    brow; its sides are a concave footslope and then the land's own fall, laid back in grass where the dell is shallow
    and standing in rock where it is deep (its mouth, where the sea cliff turns inland), each side by its own noise.
    Where the land is lower than the floor (the sand by the foot) a bank comes down to it. -> the height."""
    X, Y = G["X"], G["Y"]
    G["co_road"] = np.zeros(X.shape)
    for rd in DELLS:
        pts = chaikin([(float(p), float(q)) for p, q in rd["pts"]], 2)
        d, along, L = S.line_d(X, Y, pts)
        j, i = int((pts[-1][1] + S.HALF) / S.CELL), int((pts[-1][0] + S.HALF) / S.CELL)
        ztop = float(np.median(h[j - 4:j + 5, i - 4:i + 5]))
        t = np.clip((along - rd["start"]) / max(L - 6.0 - rd["start"], 1.0), 0.0, 1.0)
        z = rd["z0"] + (ztop - rd["z0"]) * S.ease(t)
        half = rd["half"] * (0.7 + 0.6 * fbm(X, Y, 34.0, 1111, 2)) + 9.0 * smooth(along, L - 30.0, L)
        deep = smooth(ztop - z, 5.0, 12.0)
        side = DELL_SIDE[0] + (DELL_SIDE[1] - DELL_SIDE[0]) * deep * (0.55 + 0.9 * noise(X, Y, 26.0, 1113)) + 0.25 * (noise(X, Y, 41.0, 1115) - 0.5)
        off = np.maximum(d - half, 0.0)
        rise_ = DELL_FOOT * np.minimum(off, DELL_LAP) + np.maximum(side, 0.3) * np.maximum(off - DELL_LAP, 0.0)
        near = (d < 70.0) & (G["sds"] > 1.5)
        h = np.where(near, np.clip(h, z - 0.5 * off, z + rise_), h)
        G["co_road"] = np.maximum(G["co_road"], (d < half) * 1.0)
        G.setdefault("co_roads", {})[rd["name"]] = dict(pts=pts, L=L, ztop=ztop)
    return h


def relief(G):
    """The lowland over the datum: the plains roll, knolls and scarps stand on them, swales lie in them, rock outcrops
    stand by the coasts; calm where FLATS and the pads say so."""
    X, Y = G["X"], G["Y"]
    r = ROLL[0] * (fbm(X, Y, 150.0, 801, 2) - 0.5) * 2.0 + ROLL[1] * (fbm(X, Y, 45.0, 803, 2) - 0.5) * 2.0
    calm = np.zeros(X.shape)
    for (cx, cy, hx, hy) in FLATS:
        calm = np.maximum(calm, S.pad_weight(X, Y, cx, cy, hx, hy, 30.0))
    for (cx, cy, hx, hy, z, margin) in PADS.values():
        calm = np.maximum(calm, S.pad_weight(X, Y, cx, cy, hx, hy, 30.0))
    # (the tableland is building ground: its rolling is calmer, a fifth of the plain's, and its knolls and swales a third as high)
    upl = smooth(table(G), 0.2, 0.8)
    calm = np.maximum(calm, 1.0 * upl)
    r = r * (1.0 - 0.8 * calm)
    for k, (cx, cy, rx, ry, hh) in enumerate(KNOLLS):
        th = np.arctan2((Y - cy) / ry, (X - cx) / rx)
        rho = np.hypot((X - cx) / rx, (Y - cy) / ry) / S.lobe(th, 60 + k, (0.16, 0.12, 0.08))
        r = r + hh * S.smooth(1.0 - rho, 0.0, 1.0) * (1.0 - (0.65 if abs(hh) < 4.0 else 0.0) * upl)                 # (concave at the foot, convex at the brow)
    for k, (cx, cy, rx, ry, hh, face) in enumerate(SCARPS):
        a = math.radians(face)
        th = np.arctan2((Y - cy) / ry, (X - cx) / rx)
        rho = np.hypot((X - cx) / rx, (Y - cy) / ry) / S.lobe(th, 160 + k, (0.18, 0.13, 0.09))
        # u: metres towards the face from the scarp's middle; the face stands where the outline is on that side, and
        # wanders (a rock face is never a straight line)
        u = (X - cx) * math.cos(a) + (Y - cy) * math.sin(a)
        ext = abs(rx * math.cos(a)) + abs(ry * math.sin(a))
        back = smooth(u, -ext * 0.9, ext * 0.2)                       # (the gentle back)
        brink = ext * (0.34 + 0.16 * (noise(X, Y, 11.0, 171 + k) - 0.5) * 2.0)
        drop = 1.0 - smooth(u, brink, brink + 1.6)                    # (the rock face: the whole height in a metre and a half)
        side = smooth(1.0 - rho, 0.0, 0.55)
        r = r + hh * back * drop * side
    stony = np.zeros(X.shape)
    for k, (cx, cy, rad, hh) in enumerate(OUTCROPS):
        # (two or three rock lumps of different heights grown together, each with a broken top: not a ring)
        g = np.random.default_rng(1260 + k)
        a0 = g.uniform(0, 2 * math.pi)
        lumps = [(0.0, 0.0, rad * 0.8, 1.0), (math.cos(a0) * rad * 0.7, math.sin(a0) * rad * 0.7, rad * 0.6, g.uniform(0.5, 0.75)),
                 (math.cos(a0 + 2.3) * rad * 0.65, math.sin(a0 + 2.3) * rad * 0.65, rad * 0.5, g.uniform(0.3, 0.55))]
        top = np.zeros(X.shape)
        for i, (dx, dy, rr, sh) in enumerate(lumps):
            d = np.hypot(X - cx - dx, Y - cy - dy)
            edge = rr * S.lobe(np.arctan2(Y - cy - dy, X - cx - dx), 260 + 5 * k + i, (0.22, 0.16, 0.1))
            t = np.clip((edge - d) / rr, 0.0, 1.0)
            tilt = 0.12 * ((X - cx - dx) * math.cos(a0 + i) + (Y - cy - dy) * math.sin(a0 + i)) / rr
            top = np.maximum(top, np.where(d < edge, hh * sh * smooth(t, 0.0, 0.3) * (0.9 + tilt + 0.14 * (noise(X, Y, 2.2, 271 + k + i) - 0.5)), 0.0))
        r = r + top
        stony = np.maximum(stony, smooth(top, 0.3, 1.0))
    G["co_stony"] = stony
    # the tableland: the whole south stands S.TABLE_Z over the sea (the datum there is 6.5 m), its relief on top of it
    r = r + table(G) * (S.TABLE_Z - S.datum(Y))
    cr = crags(G)
    r = np.maximum(r, cr - S.datum(Y))
    return r


# ------------------------------------------------------------------ the shore
def beach_field(G):
    """-> (the beaches' weight 0..1 on the grid: 1 within BEACH_REACH of a run of BEACH_RUNS, fading over 14 m along the
    coast at a run's ends; the gaps' weight 0..1: where a beach has no bluff behind it)."""
    X, Y = G["X"], G["Y"]
    ring = chaikin([(float(a), float(b)) for a, b in COAST] + [(float(COAST[0][0]), float(COAST[0][1])), (float(COAST[1][0]), float(COAST[1][1]))], 2)
    rx, ry = np.array([p[0] for p in ring]), np.array([p[1] for p in ring])
    pts = []
    for (p, q) in BEACH_RUNS:
        i0 = int(np.argmin(np.hypot(rx - p[0], ry - p[1])))
        i1 = int(np.argmin(np.hypot(rx - q[0], ry - q[1])))
        idx = list(range(i0, i1 + 1)) if i1 >= i0 else list(range(i0, len(rx))) + list(range(0, i1 + 1))
        x, y, s = resample(rx[idx], ry[idx], 1.0)
        pts.append(np.stack([x, y], axis=1))
    d, _ = cKDTree(np.concatenate(pts)).query(np.stack([X.ravel(), Y.ravel()], axis=1), distance_upper_bound=BEACH_REACH + 20.0, workers=-1)
    d = np.where(np.isfinite(d), d, 1e3).reshape(X.shape)
    w = 1.0 - smooth(d, BEACH_REACH, BEACH_REACH + 14.0)
    # (the contract: along the seam the land is the datum, a gate's ground too. No beach shapes the land within 26 m of
    # the seam or 44 m of a gate, and none north of the seam: the massif's coast is cliff)
    w = w * smooth(-G["seam"], 6.0, 26.0)
    for g in (S.GATE_W, S.GATE_M, S.GATE_E):
        w = w * smooth(np.hypot(X - g[0], Y - g[1]), 26.0, 44.0)
    gap = np.zeros(X.shape)
    for (gx, gy, gr) in GAPS:
        gap = np.maximum(gap, 1.0 - smooth(np.hypot(X - gx, Y - gy), gr, gr + 10.0))
    # (the harbours' strands are gaps: the plan brings the land down to a quay there anyway)
    # (player one's only: player two's landing lies under the tableland's cliff, and the pier's road is its way up)
    for pt in (PORT0,):
        gap = np.maximum(gap, 1.0 - smooth(np.hypot(X - pt["origin"][0], Y - pt["origin"][1]), 40.0, 56.0))
    return w, gap


def shore(G, land):
    """The land brought down to the sea. -> (height, the sand's share 0..1).

    A BEACH (BEACH_RUNS): pale sand rising BEACH_SLOPE from the water for SAND_W metres, then a low rock bluff
    (BLUFF_H: one or two beds of the plan's rock), behind whose brink the land comes up to the plain over BLUFF_RUN: a
    coast that steps down to the sea, as the concept's. In a GAP there is no bluff: the sand runs up into a grassy dune
    slope (a unit's way down to the beach, and a landing's way up).
    A CLIFF (everywhere else, the massif too): a rock foot at the waterline, then the land stands to its brink
    (CLIFF_W from the water)."""
    X, Y, sd = G["X"], G["Y"], G["sds"]
    bw, gap = beach_field(G)
    sdp = np.maximum(sd, 0.0)
    sw = SAND_W[0] + (SAND_W[1] - SAND_W[0]) * fbm(X, Y, 48.0, 963, 2) + 1.6 * (noise(X, Y, 9.0, 964) - 0.5)
    sand = 0.25 + BEACH_SLOPE * np.minimum(sdp, sw) + 0.06 * np.maximum(sdp - sw, 0.0)
    # the bluff: its brink's height over the sand's top, the land behind it
    bh = BLUFF_H[0] + (BLUFF_H[1] - BLUFF_H[0]) * noise(X, Y, 36.0, 965)
    broad = gauss(land, 7.0 / S.CELL)
    brink = np.minimum(0.25 + BEACH_SLOPE * sw + bh, np.maximum(broad, 0.25 + BEACH_SLOPE * sw + 2.0))
    # (the plain's broad form comes down to the brink; what stands ON it, an outcrop, a scarp's face, a mine's crag,
    # keeps its own height from a few metres behind the brink)
    fine = land - broad
    come = smooth(sdp, sw + 2.5, sw + 2.5 + BLUFF_RUN)
    for (cx, cy, hx, hy, z, margin) in PADS.values():                # (a town's level ground stands whole to the bluff: no fall beside it)
        come = np.maximum(come, S.pad_weight(X, Y, cx, cy, hx, hy, 36.0))
    behind = brink + np.maximum(broad - brink, 0.0) * come + fine * smooth(sdp, sw + 2.0, sw + 7.0)
    behind = np.minimum(behind, np.maximum(land, sand))
    hbluff = sand + (behind - sand) * smooth(sdp, sw, sw + 1.4)
    hdune = sand + (np.maximum(land, sand) - sand) * smooth(sdp, sw * DUNE[0], sw * DUNE[0] + DUNE[1])
    hb = hbluff * (1.0 - gap) + hdune * gap
    # the tableland's sea cliff behind a beach: the sand as it is, then the rock stands up to the upland in a face
    # CLIFF_FACE wide (so the plan's beds give it ledges), with a broad ledge part of the way up along some stretches
    # (level: grass and bushes grow on it) and talus fans against its foot (TALUS: debris just under the rock's slope)
    up = smooth(table(G), 0.3, 0.7)
    fw = CLIFF_FACE[0] + (CLIFF_FACE[1] - CLIFF_FACE[0]) * noise(X, Y, 14.0, 1121)
    top = np.maximum(land, sand)
    hcl = sand + (top - sand) * smooth(sdp, sw, sw + fw)
    lw = LEDGE[2] * smooth(noise(X, Y, 31.0, 1123), 0.5, 0.66)
    lz = sand + (top - sand) * (LEDGE[0] + (LEDGE[1] - LEDGE[0]) * noise(X, Y, 44.0, 1125))
    hcl = np.where((lw > 0.4) & (sdp < sw + fw * 0.45 + lw), np.minimum(hcl, slabs_(lz)), hcl)
    tout = TALUS[1] * smooth(noise(X, Y, 27.0, 1127), 0.42, 0.7)
    tal = sand + np.minimum(TALUS[0] * np.maximum(sdp - (sw - tout), 0.0), TALUS[2] * (0.5 + 0.5 * noise(X, Y, 9.0, 1129)))
    talus = (tout > 0.3) & (tal > hcl + 0.1) & (sdp < sw + fw) & (up > 0.5)
    hcl = np.where(talus, tal, hcl)
    hb = hb * (1.0 - up) + hcl * up
    G["co_talus"] = talus * up
    # the cliff
    cw = CLIFF_W[0] + (CLIFF_W[1] - CLIFF_W[0]) * noise(X, Y, 28.0, 961)
    foot = 0.7 + 0.04 * sdp
    hc = foot + (np.maximum(land, foot) - foot) * smooth(sd, cw - 3.0, cw)
    h = hc * (1.0 - bw) + hb * bw
    st = stacks(G, sd)
    h = np.where(st > 0.0, st, h)
    cr = crags(G) * G.get("wc", 1.0)
    h = np.where((cr > h) & (sd > 10.0), np.minimum(cr, np.maximum(land, h)), h)      # (a mine's crag stands whole, whatever the shore is)
    h = roads(G, h)                                                   # (the dells)
    # the sand's share: the strand itself, and a gap's dune up to where the grass takes it
    sandy = bw * ((1.0 - smooth(sdp, sw - 0.5, sw + 0.5)) * (1.0 - gap) + gap * (1.0 - smooth(sdp, sw * 1.1, sw * 1.1 + 6.0)))
    sandy = np.where(st > 0.0, 0.0, sandy) * (1.0 - G["co_talus"])
    G["co_beach"], G["co_gap"], G["co_sandw"], G["co_stack"] = bw, gap, sw, st > 0.0
    return h, sandy


# ------------------------------------------------------------------ the bake's hooks
def _port(pt, team):
    return S.HP.port(team, pt["origin"], pt["yaw"], pt["flip"])


def props(G, add):
    """The region's own props (perazim_bake.props calls it): add(mesh, x, y, yaw, scale, tags, z or None).
    Boulders in bands at the bluffs' feet and on the cliffs' rock foot (the concept's boulder bands between the grass
    and the sand), by the outcrops and the scarps' faces; a rowboat drawn up on three beaches; the harbours' timber:
    a zig-zag boardwalk over each quay to the pier's root, piles along the quay's wall."""
    if PZC is None:
        return
    X, Y, h, sd = G["X"], G["Y"], G["h"], G["sds"]
    N, CELL, HALF = S.N, S.CELL, S.HALF
    at = lambda a, x, y: a[int(np.clip((y + HALF) / CELL, 0, N - 1)), int(np.clip((x + HALF) / CELL, 0, N - 1))]
    rng = np.random.default_rng(911)
    drop = ndimage.maximum_filter(h, 5) - ndimage.minimum_filter(h, 5)
    ok = ~G["bed"] & (G["pads_w"] < 0.3) & ~G["mine_mask"] & (G["pathd"] > 4.0) & ~G["quay"] & (G["seam"] < 0.0)
    for b in G["NET"]["bridges"].values():
        ok &= b["d"] > 9.0
    # (a boulder stands at the FOOT of a face: level ground under it, a face of a metre and more within 2.5 m)
    low = ndimage.minimum_filter(h, 13)                             # (the lowest ground under a boulder's 4 m)
    foot = ok & (drop < 0.3) & (h - low <= 0.4) & (ndimage.maximum_filter(h, 15) - h > 1.2) & (sd > 3.5)
    cand = foot & ((sd < 40.0) | (G["rock"] > 0.0) | (ndimage.maximum_filter(G["rock"], 15) > 0.5))
    jj, ii = np.nonzero(cand)
    placed = []
    if len(jj):
        order = rng.permutation(len(jj))
        want = 150
        for o in order:
            x, y = float(X[jj[o], ii[o]]), float(Y[jj[o], ii[o]])
            near_sea = sd[jj[o], ii[o]] < 40.0
            gap = 7.0 if near_sea else 11.0
            if any((x - px) ** 2 + (y - py) ** 2 < gap * gap for (px, py) in placed):
                continue
            placed.append((x, y))
            kind = "ABC"[int(rng.integers(0, 3))]
            # (bedded: its foot a hand under the lowest ground beneath it, so no edge of it hangs over a slab step)
            add("SM_RD_SeaRock_%s" % kind, x, y, float(rng.uniform(0, 360)), float(rng.uniform(0.75, 1.2)), (), float(low[jj[o], ii[o]]) - 0.12)
            if len(placed) >= want:
                break
    # rowboats drawn up on the sand
    for (x, y, yaw) in ((-214.0, 16.0, 20.0), (150.0, -70.0, 130.0), (-112.0, -262.0, 70.0)):
        best = None
        for dx in np.arange(-10.0, 10.5, 1.0):
            for dy in np.arange(-10.0, 10.5, 1.0):
                px, py = x + dx, y + dy
                if at(G["beach"], px, py) > 0.8 and 1.0 < at(h, px, py) < 1.8 and at(drop, px, py) < 0.3 and (best is None or dx * dx + dy * dy < best[0]):
                    best = (dx * dx + dy * dy, px, py)
        if best:
            add("SM_RD_Rowboat", best[1], best[2], yaw, 1.0)
    # the crags' rock over the portals (the plan's tunnel is an open cut roofed with plain dark blocks: on a 10 m crag its
    # front showed as a dark panel over the portal)
    for (name, hu, hv, top) in CRAGS:
        md = S.MINES[name]
        add("SM_RD_CragLintel", md["pos"][0], md["pos"][1], md["yaw"], 1.0, (), md["floor"])
    # the harbours' timber
    # (player one's quay only. Phase 3: player two's harbour is the walked zig-zag pier and its wharf, the lead's
    # SM_RD_ZigPier and SM_RD_Wharf: perazim_plan.PIER1, perazim_bake.props)
    for team, pt in ((0, PORT0),):
        add("SM_RD_PierWalk", pt["origin"][0], pt["origin"][1], pt["yaw"], 1.0, (), S.HP.DOCK_Z)


def ecology(G, E):
    """The region's say in what grows where (perazim_bake.ecology calls it after its own rules): E holds `trees`,
    `cold`, `hard`. The concept's lowland: OPEN meadows, trees at their edges: pine woods on the wooded ridge by mine 5,
    at the forest edge by mine 3, on the west beach and under the east mountain; round broadleaf groves along the
    mountain's foot and by the river; cherry blossom on the peninsula, by the east cove, on the south-east headland and
    in the south (G["blossom"]: trees() turns the broadleaf trees there into blossom trees)."""
    X, Y = G["X"], G["Y"]
    mine = G["seam"] < -S.SEAM_BAND
    own = smooth(-G["seam"], S.SEAM_BAND, 3.0 * S.SEAM_BAND)

    def blob(cx, cy, rx, ry, k):
        th = np.arctan2((Y - cy) / ry, (X - cx) / rx)
        return 1.0 - smooth(np.hypot((X - cx) / rx, (Y - cy) / ry) / S.lobe(th, 600 + k, (0.2, 0.15, 0.1)), 0.55, 1.0)

    # the open plain: the bake's own groves thinned to a lone tree here and there (its lines along the cliffs' feet and
    # the banks stay at the edges: within 30 m of the sea, of the mountain's foot)
    edge = np.maximum(1.0 - smooth(G["sds"], 22.0, 40.0), 1.0 - smooth(-G["seam"], 14.0, 30.0))
    keep = OPEN + (1.0 - OPEN) * edge * 0.55
    E["trees"] = np.where(mine, E["trees"] * (1.0 - own * (1.0 - keep)), E["trees"])
    pink = np.zeros(X.shape)
    for k, (cx, cy, rx, ry, dens) in enumerate(GROVES):
        w = blob(cx, cy, rx, ry, k) * mine
        E["trees"] = np.maximum(E["trees"], dens * w * (E["hard"] < 0.5))
        E["cold"] = np.where(w > 0.3, E["cold"] * (1.0 - w), E["cold"])
    for k, (cx, cy, rx, ry, dens) in enumerate(BLOSSOM):
        w = blob(cx, cy, rx, ry, 40 + k) * mine
        E["trees"] = np.maximum(E["trees"], dens * w * (E["hard"] < 0.5))
        E["cold"] = np.where(w > 0.2, E["cold"] * (1.0 - w), E["cold"])
        pink = np.maximum(pink, smooth(w, 0.05, 0.5))
    for k, (cx, cy, rx, ry, dens) in enumerate(PINES):
        w = blob(cx, cy, rx, ry, 80 + k) * mine
        E["trees"] = np.maximum(E["trees"], dens * w * (E["hard"] < 0.5))
        E["cold"] = np.maximum(E["cold"], w)
        pink = pink * (1.0 - w)
    G["blossom"] = pink
    # (the sea cliffs' talus is bare: the ground's layers read it as scree, as the peaks' is)
    if "co_talus" in G:
        G["rock"] = np.maximum(G["rock"], 0.75 * G["co_talus"])
    if HOOK_BAKE:
        _hook()


def trees(G, SC):
    """After the bake's place_trees: the broadleaf trees that stand where G["blossom"] says so become cherry-blossom
    trees (SM_RD_Blossom_A..C_Trunk / _Leaves, pzassets_coast.py: the forest's builder takes any *_Trunk kind with its
    *_Leaves from /Game/Redesign/Meshes). SC: {mesh: (n, 5) x, y, z, yaw, scale}, changed in place and returned."""
    if "blossom" not in G:
        return SC
    N, CELL, HALF = S.N, S.CELL, S.HALF
    moved = {k: [] for k in BLOSSOM_KINDS}
    for mesh in [m for m in SC if m.startswith("SM_Tree2_")]:
        a = SC[mesh]
        if not len(a):
            continue
        j = np.clip(((a[:, 1] + HALF) / CELL).astype(int), 0, N - 1)
        i = np.clip(((a[:, 0] + HALF) / CELL).astype(int), 0, N - 1)
        dice = S.hash01(np.round(a[:, 0] * 8).astype(np.int64), np.round(a[:, 1] * 8).astype(np.int64), 977)
        pink = dice < G["blossom"][j, i] * 0.92
        if not pink.any():
            continue
        b = a[pink].copy()
        pick = S.hash01(np.round(b[:, 0] * 8).astype(np.int64), np.round(b[:, 1] * 8).astype(np.int64), 978)
        big = "Tree2_A" in mesh or "Tree2_B" in mesh
        kind = np.where(pick < (0.2 if big else 0.5), 1, np.where(pick < (0.55 if big else 0.9), 0, 2))        # B small, A middle, C large
        b[:, 4] = 0.85 + 0.35 * S.hash01(np.round(b[:, 0] * 8).astype(np.int64), np.round(b[:, 1] * 8).astype(np.int64), 979)
        for k, nm in enumerate(BLOSSOM_KINDS):
            if (kind == k).any():
                moved[nm].append(b[kind == k])
        SC[mesh] = a[~pink]
    for nm, parts in moved.items():
        if parts:
            add = np.concatenate(parts).astype(np.float32)
            SC[nm] = np.concatenate([SC[nm], add]) if nm in SC else add
    return SC


def ground(G, L, mf=2):
    """After the bake's layers(): this region's say in the ground's layers (the masks at CELL / mf).
    - Sand: a beach is the path layer ALONE and whole (the bake's beach was the path layer by a noise, 0.5 to 1, with
      gravel in blotches and a dark shingle line at the water: the "scalloped brown spots" of phase 1). No gravel, dirt,
      cobble or moss on it.
    - The quays are sand hards (the concept has no stone quay: a timber pier on a beach), under the boardwalk.
    - The worn tracks and yards of this region are EARTH (the dirt layer), because the path layer's texture is now the
      sand's (sand_texture)."""
    up = lambda a, order=1: ndimage.zoom(np.asarray(a, np.float64), mf, order=order, mode="nearest") if mf != 1 else np.asarray(a, np.float64)
    h = up(G["h"])
    wet = up(~np.isnan(G["water"]), 0) > 0.5
    coast = up(G["seam"]) < 0.0
    sand = np.clip(up(G["beach"]) * 1.25, 0, 1) * (1.0 - smooth(h, 2.6, 3.6)) * (~wet)
    # (the strip at the waterline everywhere on a beach: sand right to the water)
    sds = up(np.clip(G["sds"], -10.0, 60.0))
    sand = np.maximum(sand, up(G["co_beach"]) * (1.0 - smooth(sds, 5.0, 9.0)) * (h < 2.0) * (~wet) * (up(G["co_stack"] * 1.0) < 0.5))
    quay = up(G["quay"] * 1.0, 0) > 0.5
    sand = np.where(quay, 1.0, sand)
    track = np.clip(L["path"], 0, 1) * (1.0 - sand) * coast
    L["dirt"] = np.clip(np.maximum(L["dirt"] * (1.0 - sand), track), 0, 1)
    L["path"] = np.where(coast | quay, np.where(wet, L["path"], sand), L["path"])
    for k in ("gravel", "cobble", "moss"):
        L[k] = np.where(wet, L[k], L[k] * (1.0 - sand))
    # (a worn track is earth, not a gravelled road)
    L["gravel"] = L["gravel"] * (1.0 - 0.6 * smooth(track, 0.15, 0.6))
    L["cobble"] = L["cobble"] * (1.0 - 0.7 * smooth(track, 0.15, 0.6))
    if "grass" in L:                                                  # (rddress.scatter's grass, weeds and flowers: none on the sand)
        L["grass"] = L["grass"] * (1.0 - sand)
    # the outcrops' tops: bare stone and scree, a little grass in the joints
    stony = up(G["co_stony"]) * coast * (~wet)
    n = up(noise(G["X"], G["Y"], 2.0, 991))
    L["gravel"] = np.clip(np.maximum(L["gravel"], stony * (0.55 + 0.4 * n)), 0, 1)
    L["cobble"] = np.clip(np.maximum(L["cobble"], stony * smooth(n, 0.45, 0.7) * 0.7), 0, 1)
    if "grass" in L:
        L["grass"] = L["grass"] * (1.0 - 0.8 * stony)
    # the relief's TONE. M_RD_Ground lights a far hillside as level ground (so that slab steps do not read as stairs),
    # which also takes away the shading a rise is seen by: from the RTS camera the plain was one flat green. The masks
    # carry it instead: the side of a rise turned from the noon sun is shaded (the `shade` mask) and cool, the side
    # turned to it and the brows are warm and dry, the swales deep and lush (the `lush` mask).
    plain = coast * (~wet) * (1.0 - sand) * (1.0 - up(np.clip(G["rock"], 0, 1)))
    sunf = up(np.clip(G["sunf"], -0.3, 0.3))
    hb = gauss(G["h"], 12.0 / S.CELL)
    hollow = up(np.clip((hb - G["h"]) / 1.5, -1.0, 1.0)) * (up(np.clip(G["drop3"], 0, 2)) < 0.6)
    L["shade"] = np.clip(L["shade"] + plain * TONE[0] * np.clip(-sunf, 0.0, 0.18) / 0.18, 0, 1)
    L["lush"] = np.clip(L["lush"] + plain * (TONE[1] * hollow - TONE[2] * np.clip(sunf, -0.18, 0.18) / 0.18), 0, 1)
    return L


def stones(G, things):
    """After the bake's dress(): no pebbles, cobbles or rubble on the sand, but for one in twelve (shingle). The
    scatter lays pebbles on the path layer as on a gravelled track, densest where the ground is level, and the bake
    then paints gravel under every pebble: a beach's level stretches came out as pale gravel lenses 30 m long.
    things: [(kind, x, y, z, yaw, scale, tint)]."""
    N, CELL, HALF = S.N, S.CELL, S.HALF
    sand = (G["beach"] > 0.3) | G["quay"]
    out = []
    for t in things:
        if any(k in t[0] for k in ("Pebble", "Cobble", "Rubble", "SetStone", "CutBlock")):
            j, i = int(np.clip((t[2] + HALF) / CELL, 0, N - 1)), int(np.clip((t[1] + HALF) / CELL, 0, N - 1))
            if sand[j, i] and float(S.hash01(np.int64(round(t[1] * 8)), np.int64(round(t[2] * 8)), 983)) > 0.08:
                continue
        out.append(t)
    return out


def sand_texture(path):
    """T_HC_path.png (the ground's path layer, this map's own copy) as pale sand: the redesign's path tile lifted to
    SAND_TINT's mean, its grain kept. The beaches of phase 1 were the bake's tan-brown track colour."""
    from PIL import Image
    src = os.path.join(S.SRC, "Redesign", "Textures", "T_RD_path.png")
    a = np.asarray(Image.open(src).convert("RGB"), np.float32)
    a = a * (np.float32(SAND_TINT) / a.reshape(-1, 3).mean(axis=0))
    Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGB").save(path)


def _hook():
    """The bake (perazim_bake.py, the lead's) has two hooks for a region, props and ecology. Four things of this
    region need another place: which KIND a tree is (trees), the ground's layers on the beaches (ground), the stones the
    scatter lays on the sand (stones), the sand's colour (sand_texture). Until the bake calls them itself (four lines:
    "Coast: status"), they are wrapped round the bake's own place_trees, layers, dress and path_texture here, once. A bake that sets COAST_HOOKS = True is left alone."""
    bake = sys.modules.get("perazim_bake") or sys.modules.get("__main__")
    if bake is None or not hasattr(bake, "place_trees") or getattr(bake, "COAST_HOOKS", False) or getattr(bake, "_coast_wrapped", False):
        return
    bake._coast_wrapped = True
    pt, ly, tx, dr = bake.place_trees, bake.layers, bake.path_texture, bake.dress

    def place_trees(G):
        return trees(G, pt(G))

    def layers(G, F):
        L, FM = ly(G, F)
        return ground(G, L, bake.MF), FM

    def path_texture():
        tx()
        sand_texture(os.path.join(S.RD_OUT, "T_HC_path.png"))

    def dress(G, F, L):
        return stones(G, dr(G, F, L))

    bake.place_trees, bake.layers, bake.path_texture, bake.dress = place_trees, layers, path_texture, dress
    print("coast: the bake's place_trees, layers, dress and path_texture are wrapped (perazim_coast.trees, ground, stones, sand_texture)")
