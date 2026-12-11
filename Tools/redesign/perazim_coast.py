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
"""
import math

import numpy as np
from scipy import ndimage

import perazim_shared as S
from perazim_shared import smooth, noise, fbm, gauss

# ---- the island's outline, clockwise from the massif's south-west corner (x, y). South of the seam it is the concept's
# own coast (traced from the picture: perazim_shared's mapping); round the massif it keeps 20 m and more outside every
# shelf and spur of perazim_peaks.py (the plan checks: `coast clearance`).
COAST = [
    # the massif: west side, north side, east side
    (-140, 110), (-148, 126), (-148, 150), (-144, 180), (-140, 210), (-136, 240), (-128, 268), (-114, 296), (-88, 318), (-50, 332), (-10, 338), (30, 338),
    (70, 328), (102, 320), (132, 306), (160, 286), (184, 262), (204, 238), (220, 210), (232, 180), (242, 150), (250, 124), (252, 102), (246, 84),
    # the east coast: rock, a small beach, the east cove
    (224, 74), (210, 70), (198, 66), (202, 59), (213, 51), (220, 41), (211, 32), (198, 28), (200, 16), (200, 3), (204, -10), (209, -22), (203, -34), (195, -45), (184, -54),
    (173, -62), (162, -68), (150, -74), (137, -79), (127, -86), (118, -96), (110, -107), (106, -120), (116, -129), (128, -131), (139, -125), (150, -121), (160, -111),
    (171, -113), (179, -107), (187, -113), (193, -122), (203, -131), (209, -143), (221, -150), (233, -155), (240, -166),
    # the south-east headland's long beach, the bay
    (231, -176), (218, -180), (205, -184), (194, -190), (185, -200), (175, -209), (168, -220), (159, -230), (148, -238), (139, -248), (128, -255), (115, -260), (102, -262),
    (88, -262), (75, -260), (62, -257), (50, -251), (39, -243), (28, -238),
    # player two's headland
    (27, -245), (36, -252), (42, -263), (39, -275), (33, -286), (26, -296), (16, -304), (4, -310), (-11, -314), (-22, -309), (-32, -306), (-43, -300), (-57, -299), (-69, -295),
    (-82, -292), (-95, -287), (-105, -278), (-111, -266), (-110, -253), (-105, -241), (-107, -227), (-112, -215),
    # the south-west: the cove, the wooded head under the peninsula
    (-124, -209), (-137, -207), (-150, -210), (-163, -209), (-176, -209), (-188, -203), (-190, -191), (-188, -180), (-190, -168), (-186, -158), (-186, -150),
    # the cherry-blossom peninsula (the river's two arms cut it off: the plank bridges)
    (-194, -143), (-203, -137), (-215, -134), (-228, -130), (-236, -120), (-241, -107), (-241, -94), (-232, -84), (-224, -73), (-216, -62), (-205, -55), (-196, -49), (-192, -40),
    # the north meadow's west beach, player one's harbour
    (-196, -34), (-206, -33), (-216, -28), (-224, -18), (-228, -5), (-224, 8), (-216, 19), (-205, 28), (-195, 38), (-196, 50), (-170, 58), (-146, 62), (-138, 74),
    (-137, 90), (-138, 102),
]
# beaches: sand comes down to the water within these (x, y, radius); everywhere else the coast is a rock cliff
BEACHES = [(-225, -10, 26), (-205, 30, 24), (-176, 58, 22), (-146, 70, 22), (-138, 96, 14),
           (-240, -100, 22), (-226, -128, 20), (-196, -142, 14),
           (-124, -212, 18), (-108, -250, 22), (-100, -280, 20), (-62, -298, 20), (-20, -310, 14),
           (36, -270, 26), (40, -245, 16), (75, -258, 22), (115, -258, 22), (150, -236, 22), (185, -200, 22), (215, -180, 20), (238, -165, 14),
           (108, -110, 18), (112, -90, 16), (125, -126, 16), (202, -12, 16), (205, 10, 14), (197, -40, 14), (204, 62, 13)]
BEACH_SLOPE, DUNE0, DUNE1 = 0.085, 24.0, 52.0     # the sand's rise a metre; from DUNE0 to DUNE1 m of the water the land comes up to the meadow
CLIFF_W = (5.0, 9.0)                               # m from the waterline to a cliff's brink (it wanders between the two)
# the sea stack and the rocks in the shallows (x, y, radius, height)
STACKS = [(-190.0, 162.0, 13.0, 21.0), (-170.0, 140.0, 3.5, 3.0), (-176.0, 184.0, 4.0, 4.5), (-166.0, 122.0, 2.5, 2.0), (-206.0, 144.0, 3.0, 2.5),
          (-146.0, -236.0, 4.0, 3.5), (-160.0, -256.0, 5.0, 4.0), (-136.0, -262.0, 3.5, 2.5), (-176.0, -226.0, 3.0, 2.5), (-126.0, -290.0, 4.0, 3.0),
          (232.0, 44.0, 4.0, 3.0), (226.0, 12.0, 3.0, 2.0), (236.0, -120.0, 4.0, 3.0), (70.0, -290.0, 3.0, 2.0)]

# ---- the lowland's relief over the datum. Knolls, ridges and swales: (x, y, rx, ry, height; negative: a hollow).
KNOLLS = [
    (-128, -172, 44, 19, 9.0),                     # the wooded ridge above-left of player two: mine 5 is cut into its east end
    (-190, -112, 24, 20, 7.0),                     # the peninsula's rock knoll: mine 4
    (-170, -80, 30, 22, 1.5),
    (-60, 34, 42, 30, 2.4), (-140, 12, 32, 24, 2.0), (-100, 56, 28, 20, -1.2), (10, 30, 26, 20, 1.2),
    (150, 24, 32, 30, 2.6), (178, -22, 20, 34, 4.0), (150, -56, 26, 18, 2.4),
    (92, -40, 36, 28, 2.8), (20, -120, 46, 32, 2.0), (-20, -172, 30, 22, -1.4), (62, -200, 36, 25, -1.2), (120, -170, 30, 22, 1.6),
    (176, -150, 30, 20, 4.5), (-20, -90, 30, 24, 1.4),
]
ROLL = (1.2, 0.5)                                  # the rolling of the plains: metres of the long (150 m) and the short (45 m) swell
# calm ground for building: the relief is taken down to a fifth within these (cx, cy, hx, hy)
FLATS = [(40.0, -130.0, 56.0, 40.0), (-70.0, 0.0, 66.0, 40.0), (130.0, -20.0, 30.0, 36.0), (80.0, -215.0, 40.0, 22.0)]

# ---- the river below the gate: the main river to where it parts, and the two arms round the peninsula to the sea
REACH = dict(
    river=dict(pts=[S.RIVER_GATE, (66, 92), (58, 78), (66, 66), (84, 54), (104, 42), (102, 30), (84, 25), (74, 13), (56, 2), (40, -12), (24, -26), (4, -22), (-16, -17), (-36, -28),
                    (-52, -42), (-76, -52)], w=6.0, depth=1.0),
    arm_n=dict(pts=[(-76, -52), (-92, -47), (-120, -38), (-140, -38), (-172, -42), (-196, -44), (-240, -48)], w=5.5, depth=1.0),
    arm_s=dict(pts=[(-76, -52), (-83, -68), (-92, -86), (-96, -112), (-110, -136), (-138, -148), (-172, -150), (-196, -150), (-240, -154)], w=5.5, depth=1.0),
)
PROFILE = dict(river=[(0.0, S.RIVER_GATE_Z), (0.3, 7.0), (0.62, 5.5), (1.0, 3.0)], arm_n=[(0.0, 3.0), (0.45, 1.0), (0.66, 0.0), (1.0, 0.0)],
               arm_s=[(0.0, 3.0), (0.4, 1.25), (0.62, 0.0), (1.0, 0.0)])
# how much of the river runs in a cut channel (rock banks a unit does not climb); the rest has banks laid back (fords)
CUT_SHARE = 0.6
# the plank bridges: name -> (reach, where it crosses, its length, the deck over the water)
BRIDGES = dict(mid=("river", (40.0, -12.0), 13.0, 2.0), ford=("river", (-2.0, -21.0), 12.0, 2.0), pen_n=("arm_n", (-140.0, -38.0), 12.0, 2.25), pen_s=("arm_s", (-92.0, -86.0), 12.0, 2.5))

# ---- the harbours (highcliff_plan.port: origin = the middle of the quay's landward side, the pier's turn, the mirror)
PORT0 = dict(origin=(-170.0, 52.0), yaw=180.0, flip=1.0)       # player one: the west beach under its mountain, by the sea stack
PORT1 = dict(origin=(30.0, -276.0), yaw=90.0, flip=1.0)        # player two: the south headland's pier (the concept's)
STRAND = 0.18                                      # the land comes down to a quay no steeper than this (m a metre)

PADS = dict(
    town1=(-42.0, -246.0, 40.0, 32.0, S.TOWN1_Z, 14.0),          # player two's building ground
)


def paths(B):
    """The worn tracks of the lowland: [(name, nodes)]. B: the bridges' ends (a: the north or west end, b: the other)."""
    return [
        ("south_road", [S.START1, (-22, -196), (-4, -150), (16, -96), (34, -48), B["mid"]["b"]]),
        ("north_road", [B["mid"]["a"], (48, 24), (40, 58), (38, 88), S.GATE_M, (50, 119)]),
        ("meadow_west", [(40, 58), (-4, 70), (-44, 86), (-70, 100)]),
        ("mine3_west", [(-70, 100), (-94, 98), S.GATE_W, (-112, 112)]),
        ("harbour0", [(-94, 98), (-124, 84), (-150, 66), (-166, 58)]),
        ("mine5", [S.START1, (-44, -206), (-62, -188), (-74, -182)]),
        ("ford_road", [(-4, -150), (-24, -100), (-14, -56), B["ford"]["b"]]),
        ("ford_north", [B["ford"]["a"], (-14, 20), (-4, 70)]),
        ("pen_south", [(-24, -100), (-60, -92), B["pen_s"]["b"]]),
        ("pen_in", [B["pen_s"]["a"], (-126, -90), (-158, -88)]),
        ("pen_north", [B["pen_n"]["b"], (-146, -64), (-158, -88)]),
        ("pen_out", [B["pen_n"]["a"], (-130, -10), (-90, 40), (-44, 86)]),
        ("harbour1", [(-8, -254), (10, -266), (30, -274)]),
        ("east_road", [S.GATE_E, (206, 72), (172, 44), (140, 4), (112, -44), (70, -84), (16, -96)]),
    ]


def sea_sdf(G):
    """Metres from the waterline (> 0 on land): the island and the stacks."""
    X, Y = G["X"], G["Y"]
    sd = S.poly_sdf(COAST, 2) + 3.0 * (fbm(X, Y, 30.0, 951, 2) - 0.5) * 2.0
    for k, (cx, cy, r, hh) in enumerate(STACKS):
        d = np.hypot(X - cx, Y - cy)
        rr = r * S.lobe(np.arctan2(Y - cy, X - cx), 40 + k, (0.14, 0.1, 0.07))
        sd = np.where(d < r * 2.0, np.maximum(sd, rr - d), sd)
    return sd


def relief(G):
    """The lowland over the datum: the plains roll, knolls and ridges stand on them, hollows lie in them; calm where
    FLATS and the pads say so."""
    X, Y = G["X"], G["Y"]
    r = ROLL[0] * (fbm(X, Y, 150.0, 801, 2) - 0.5) * 2.0 + ROLL[1] * (fbm(X, Y, 45.0, 803, 2) - 0.5) * 2.0
    calm = np.zeros(X.shape)
    for (cx, cy, hx, hy) in FLATS:
        calm = np.maximum(calm, S.pad_weight(X, Y, cx, cy, hx, hy, 30.0))
    for (cx, cy, hx, hy, z, margin) in PADS.values():
        calm = np.maximum(calm, S.pad_weight(X, Y, cx, cy, hx, hy, 30.0))
    r = r * (1.0 - 0.8 * calm)
    for k, (cx, cy, rx, ry, hh) in enumerate(KNOLLS):
        th = np.arctan2((Y - cy) / ry, (X - cx) / rx)
        rho = np.hypot((X - cx) / rx, (Y - cy) / ry) / S.lobe(th, 60 + k, (0.16, 0.12, 0.08))
        bump = S.smooth(1.0 - rho, 0.0, 1.0)                       # (concave at the foot, convex at the brow)
        r = r + hh * bump
    return r


def stacks(G, sd):
    """The stacks' own height (m over the sea; 0 elsewhere)."""
    X, Y = G["X"], G["Y"]
    out = np.zeros(X.shape)
    for k, (cx, cy, r, hh) in enumerate(STACKS):
        d = np.hypot(X - cx, Y - cy)
        rr = r * S.lobe(np.arctan2(Y - cy, X - cx), 40 + k, (0.14, 0.1, 0.07))
        t = np.clip((rr - d) / rr, 0.0, 1.0)
        out = np.maximum(out, np.where(d < rr, 0.6 + hh * smooth(t, 0.0, 0.55) ** 0.8 * (0.85 + 0.3 * noise(X, Y, 5.0, 45 + k)), 0.0))
    return out


def shore(G, land):
    """The land brought down to the sea. A beach: sand rising BEACH_SLOPE from the water, the land coming up to the
    meadow behind it between DUNE0 and DUNE1. A cliff: the land stands to its brink (CLIFF_W from the water) over a
    foot of rock at the waterline. -> (height, the beach's share 0..1)."""
    X, Y, sd = G["X"], G["Y"], G["sds"]
    beach = np.zeros(X.shape)
    for (bx, by, br) in BEACHES:
        beach = np.maximum(beach, 1.0 - smooth(np.hypot(X - bx, Y - by), br * 0.75, br * 1.35))
    sand = 0.25 + BEACH_SLOPE * np.maximum(sd, 0.0)
    hb = np.minimum(land, sand + (land - sand) * smooth(sd, DUNE0, DUNE1))
    cw = CLIFF_W[0] + (CLIFF_W[1] - CLIFF_W[0]) * noise(X, Y, 28.0, 961)
    foot = 0.7 + 0.04 * np.maximum(sd, 0.0)
    hc = foot + (np.maximum(land, foot) - foot) * smooth(sd, cw - 3.0, cw)
    h = hc * (1.0 - beach) + hb * beach
    st = stacks(G, sd)
    h = np.where(st > 0.0, st, h)
    return h, beach


def props(G, add):
    """The region's own props (perazim_bake.props calls it): add(mesh, x, y, yaw, scale, tags, z or None)."""
    return


def ecology(G, E):
    """The region's say in what grows where (perazim_bake.ecology calls it after its own rules): E holds `trees`,
    `cold`, `hard`. The wooded ridge by mine 5 and the forest edge by mine 3 are pine woods; the plains stay open."""
    X, Y = G["X"], G["Y"]
    for (cx, cy, rx, ry, dens) in ((-128, -172, 50, 24, 0.85), (-96, 84, 26, 16, 0.8), (-150, 40, 24, 30, 0.5), (190, 40, 20, 30, 0.5)):
        w = 1.0 - smooth(np.hypot((X - cx) / rx, (Y - cy) / ry), 0.7, 1.0)
        E["trees"] = np.maximum(E["trees"], dens * w * (E["hard"] < 0.5))
        E["cold"] = np.maximum(E["cold"], w)
