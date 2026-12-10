#!/usr/bin/env python3
"""The Catapult Tower's own engine (the owner, 2026-12-09: "its own integrated catapult that rests on top"): a big
torsion catapult built for the tower's deck, after the picture (C:/Dev/SR-batch-1209/catapulttower/catapult_tower_ref.jpg).

    Tools/.venv/Scripts/python.exe -I Tools/units/catapult_tower_engine.py [--out <SourceArt/Units/CatapultTower>] [--preview --tex <SourceArt/Redesign/Textures>]

Not the mobile catapult: half as big again, no wheels, on a turntable let into the deck. Two A-frames of heavy timber
with iron shoes and cheek plates, an iron-banded torsion drum between their heads with the long throwing arm through
it (lashed with rope), a big bucket, a windlass with two coils of rope and a crank on the right, a release lever, a
barrel and a crate at the front, a cradle with the next boulder at the front right. The boulder is 1.33 m across
(the owner, 2026-12-10: "the ball should be a little bigger too, which means you might have to adjust the catapult
size or the catapult cup size where that cannonball rests": 0.95 m before), and the engine is fitted to it: a bucket
1.6 m wide on a yoke, the arm 3.15 m to the bucket's middle, the lever outside the bucket's sweep, the cradle one
box of 1.5 m on skids outside the right sill. Built with the redesign's kit (rdkit), its
timber the tower's warm orange. Art axes: metres, +X the machine's LEFT, +Y its BACK (it faces -Y), +Z up; the origin
is the middle of the turntable on the deck.

  Chassis     the turntable, the base, the A-frames, the drum, the windlass, the barrel, the crate, the cradle
  PileStone   the boulder waiting in the cradle (the one the crewman takes: gone while he carries it); origin: its middle
  Arm         the arm and its bucket, lying level and pointing back; origin: the drum's axis
  Stone       the boulder in the bucket (hidden while the bucket is empty); origin: the arm's
  Embers      the coals glowing in it (shown while it burns); origin: the arm's
  Rope        1 m of rope standing on the windlass; the engine aims it at the arm and stretches it
  Crank       the windlass's crank; origin: the windlass's axis        Lever   the release lever; origin: its foot
  Shot        the boulder in the crewman's arms; origin: its middle
  SM_CatTower_Boulder   the boulder in flight (blocky stones black with pitch, coals in the gaps); origin: its middle
  SM_CatTower_Frag1..5  the pieces it breaks into where it lands (UVLSiege::Shatter): a lump or two of its stone each,
                        with big coals; origin: its middle

Joints without a mesh (the engine reads them from the rig): Bucket and RopeTie (on Arm), CrankGrip (on Crank),
LeverGrip (on Lever), Pile (where he takes a boulder from), StandCrank / StandPile / StandLoad (where he stands).
SM_CatTowerEngine.json is the rig in the troops' format; Tools/ue/import_catapult_tower.py adds the crewman's parts.
"""
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
_argv, sys.argv = sys.argv, sys.argv[:1]            # (catapult_art reads its own arguments at import)
import catapult_art as C                            # the kit's helpers: beam, drum, plate, bolt
sys.argv = _argv
from rdkit import Mesh, rot_x, rot_z                # noqa: E402

ARGS = sys.argv[1:]
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))


def arg(name, default):
    return ARGS[ARGS.index(name) + 1] if name in ARGS else default


OUT = arg("--out", os.path.join(ROOT, "SourceArt", "Units", "CatapultTower"))
NAME = "SM_CatTower"

# ---------------------------------------------------------------------------------------------- the numbers (metres)
TABLE_R = 2.45                                       # the turntable
SILL_X, SILL_W, SILL_H = 0.95, 0.34, 0.34            # the two long timbers of the base
SILL_Z = 0.14 + SILL_H * 0.5
SILL_TOP = 0.14 + SILL_H
HALF_LEN = 2.15
PIVOT = np.array([0.0, -0.45, 2.35])                 # the torsion drum's axis
ARM_REACH = 3.15                                     # axis -> the middle of the bucket
ROPE_ON_ARM = 2.05
REST, COCKED, LOOSED = 28.0, -24.0, 78.0             # the arm: degrees up from level, pointing back
WINCH = np.array([0.0, 1.25, 0.98])
WINCH_R = 0.24
CRANK_X = -1.10
CRANK_R = 0.30
LEVER = np.array([-1.00, 1.90, SILL_TOP])            # (outside the bucket's sweep: the bucket is 1.7 m wide)
LEVER_LEN = 0.95
BOULDER = 1.33                                       # a boulder, across (the owner, 2026-12-10: "the ball should be a little bigger": 1.4 times the first 0.95)
PILE = np.array([-1.95, -0.95, 0.30])                # the cradle (its floor's middle): one boulder waits in it, outside the right sill
CRADLE = 1.50                                        # ... its side
BUCKET_IN, BUCKET_OUT = 0.68, 0.80                   # the bucket's two rings of boards, their half widths
STAND_CRANK = np.array([-1.42, 2.02, 0.0])
STAND_PILE = np.array([-1.95, 0.28, 0.0])
STAND_LOAD = np.array([-1.32, 2.30, 0.0])
HEIGHT, RADIUS = 2.0, 0.8

IRON, BOLT, PITCH = C.IRON, C.BOLT, C.PITCH
WARM = np.array([1.0, 0.84, 0.62])                   # the tower's orange timber


def wt(r, base=0.95, var=0.07):
    return np.clip(C.wt(r, base, var) * WARM * 1.12, 0, 1)


def boulder_into(m, c, r, size=BOULDER, coals=True, seed_tint=1.0):
    """A boulder about c: blocky stones black with pitch, a big one in the middle and lumps standing out of it."""
    c = np.asarray(c, np.float64)
    s = size
    lumps = ((0, 0, 0, 0.62), (-0.24, -0.20, -0.12, 0.40), (0.25, -0.18, -0.10, 0.38), (-0.22, 0.24, -0.14, 0.38), (0.24, 0.22, -0.10, 0.40),
             (0.0, 0.02, 0.27, 0.42), (-0.26, 0.02, 0.20, 0.28), (0.27, -0.04, 0.22, 0.28), (0.02, -0.28, 0.16, 0.26), (0.0, 0.28, 0.14, 0.26),
             (0.0, 0.0, -0.30, 0.34))
    for (x, y, z, d) in lumps:
        size3 = np.array([d, d, d * 0.92]) * s
        n = np.maximum(2, np.round(size3 / (0.15 * s)).astype(int))
        occ = np.ones(tuple(n), bool)
        for _ in range(2):
            sl = tuple((slice(n[i] - 1, n[i]) if r.random() < 0.6 else slice(0, 1)) for i in range(3))
            occ[sl] = False
        m.lump(occ, size3 / n, -size3 * 0.5, "stone_dark", R=rot_z(r.uniform(0, 90)) @ rot_x(r.uniform(-18, 18)), pos=c + np.array([x, y, z]) * s,
               tint=np.asarray(PITCH) * r.uniform(0.85, 1.15) * seed_tint, ground=1.0)
    if coals:
        coals_into(m, c, r, s)


def coals_into(m, c, r, s=BOULDER):
    c = np.asarray(c, np.float64)
    for (x, y, z, d) in ((0.0, -0.33, 0.05, 0.13), (0.0, 0.34, 0.02, 0.13), (0.34, 0.0, 0.06, 0.12), (-0.34, 0.0, 0.04, 0.12), (0.04, 0.02, 0.47, 0.14),
                         (0.0, 0.0, -0.44, 0.11), (-0.30, -0.24, 0.24, 0.10), (0.30, 0.26, 0.24, 0.10), (0.22, -0.30, -0.16, 0.10), (-0.22, 0.30, -0.18, 0.10),
                         (-0.14, -0.10, 0.40, 0.09), (0.16, 0.14, 0.38, 0.09)):
        m.box(c + np.array([x, y, z]) * s, (d * s, d * s, d * s), "ember", R=rot_z(r.uniform(0, 90)), ground=1.0, edges=False, moss=float(r.random()))


# ---------------------------------------------------------------------------------------------- the parts
def build_chassis():
    m = Mesh(NAME + "_Chassis", seed=941)
    r = m.rng
    # ---- the turntable, let into the deck: boards in an iron ring, bolted
    for k, a in enumerate((0, 45, 90, 135)):
        m.box((0, 0, 0.05), (2 * TABLE_R - 0.004 * k, 2 * TABLE_R * 0.4142, 0.10 - 0.002 * k), "plank", R=rot_z(a), tint=wt(r, 0.80 - 0.04 * (k % 2)), grain=True, ground=0.92)
        m.box((0, 0, 0.03), (2 * TABLE_R + 0.10 - 0.004 * k, (2 * TABLE_R + 0.10) * 0.4142, 0.06), "metal", R=rot_z(a + 22.5), tint=IRON, ground=1.0)
    for k in range(8):
        a = math.radians(22.5 + 45 * k)
        C.bolt(m, (math.cos(a) * (TABLE_R - 0.16), math.sin(a) * (TABLE_R - 0.16), 0.10), s=0.09, axis=2)
    # ---- the base: two sills on sleepers, cross beams, a floor of boards behind the frames
    for sy in (-1.55, 0.0, 1.55):
        m.box((0, sy, 0.10 + 0.04), (2 * SILL_X + SILL_W + 0.30, 0.36, 0.09), "wood_dark", tint=wt(r, 0.62), grain=True, ground=0.95)
    for sx in (-1, 1):
        m.box((sx * SILL_X, 0, SILL_Z), (SILL_W, 2 * HALF_LEN, SILL_H), "wood", tint=wt(r, 0.9), grain=True, ground=0.92)
        for sy in (-1, 1):
            m.box((sx * SILL_X, sy * HALF_LEN, SILL_Z), (SILL_W - 0.02, 0.012, SILL_H - 0.02), "wood_end", tint=wt(r, 0.86), ground=1.0, edges=False)
            # an iron shoe at each end, bolted down into the table
            m.box((sx * SILL_X, sy * (HALF_LEN - 0.20), SILL_Z + 0.02), (SILL_W + 0.07, 0.30, SILL_H + 0.06), "metal", tint=IRON, ground=1.0)
            for dy in (-0.08, 0.08):
                C.bolt(m, (sx * (SILL_X + SILL_W * 0.5 + 0.035), sy * (HALF_LEN - 0.20) + dy, SILL_Z + 0.04), s=0.07, axis=0, out=sx)
                C.bolt(m, (sx * SILL_X, sy * (HALF_LEN - 0.20) + dy, SILL_TOP + 0.05), s=0.07, axis=2)
    for y, w in ((-1.92, 0.30), (1.92, 0.30), (-0.45, 0.28), (0.62, 0.26)):
        m.box((0, y, SILL_Z - 0.01), (2 * SILL_X + SILL_W + 0.20, w, SILL_H - 0.03), "wood_dark", tint=wt(r, 0.74), grain=True, ground=1.0)
        for sx in (-1, 1):
            m.box((sx * (SILL_X + SILL_W * 0.5 + 0.10), y, SILL_Z - 0.01), (0.012, w - 0.02, SILL_H - 0.05), "wood_end", tint=wt(r, 0.8), ground=1.0, edges=False)
    y = 0.78
    while y < 1.76:
        w = min(0.26 + 0.06 * int(r.integers(0, 3)), 1.77 - y)
        m.box((r.uniform(-0.01, 0.01), y + w * 0.5, SILL_TOP - 0.06), (2 * SILL_X - SILL_W + 0.02, w - 0.014, 0.07), "plank", tint=wt(r, 0.88, 0.1), grain=True, ground=1.0)
        y += w
    # ---- the A-frames: two raking legs a side, iron shoes, their heads capped in iron, a tie, a knee brace
    head = PIVOT.copy()
    for sx in (-1, 1):
        x = sx * SILL_X
        front, rear = np.array([x, -1.78, SILL_TOP - 0.03]), np.array([x, 0.58, SILL_TOP - 0.03])
        top = np.array([x, head[1], head[2]])
        for foot, tn in ((front, 0.96), (rear, 0.90)):
            d = (top - foot) / np.linalg.norm(top - foot)
            C.beam(m, foot, top + d * 0.30, 0.30, 0.28, "wood", wt(r, tn), up=(sx, 0, 0))
            C.plate(m, (x + sx * 0.165, foot[1] + d[1] * 0.14, SILL_TOP + 0.10), (0.04, 0.44, 0.26), bolts=((-0.12, 0.0), (0.12, 0.0)), axis=0, out=sx)
            m.box((x, foot[1], SILL_TOP + 0.04), (0.38, 0.50, 0.08), "metal", tint=IRON, ground=1.0)
        a, b = front + (top - front) * 0.46, rear + (top - rear) * 0.46
        C.beam(m, a + (sx * 0.19, 0, 0), b + (sx * 0.19, 0, 0), 0.10, 0.22, "wood_dark", wt(r, 0.72), up=(sx, 0, 0), extend=0.16)
        for p in (a, b):
            C.bolt(m, (x + sx * 0.245, p[1], p[2]), s=0.09, axis=0, out=sx)
        C.plate(m, (x + sx * 0.165, head[1], head[2]), (0.045, 0.62, 0.62), bolts=((-0.20, -0.20), (0.20, -0.20), (-0.20, 0.20), (0.20, 0.20)), axis=0, out=sx)
        m.box((x + sx * 0.23, head[1], head[2]), (0.09, 0.24, 0.24), "wood_end", tint=wt(r, 0.8), ground=1.0)
        m.box((x, head[1], head[2] + 0.40), (0.34, 0.50, 0.10), "metal", tint=IRON, ground=1.0)           # the cap over the crossed heads
    # the stop bar the arm comes up against, across the frames' front legs
    C.beam(m, (-SILL_X - 0.20, -0.98, 1.62), (SILL_X + 0.20, -0.98, 1.62), 0.22, 0.22, "wood_dark", wt(r, 0.70))
    for sx in (-1, 1):
        m.box((sx * 0.42, -0.98 + 0.115, 1.62), (0.30, 0.03, 0.20), "rope", tint=(0.86, 0.84, 0.8), ground=1.0, edges=False)      # padded with rope
    # ---- the torsion drum between the heads: dark timber in iron hoops
    for sx in (-1, 1):
        C.drum(m, (sx * 0.47, head[1], head[2]), 0.30, 0.56, "wood_dark", wt(r, 0.66), spin=22.5)
        for bx in (0.22, 0.40, 0.58, 0.74):
            C.drum(m, (sx * bx, head[1], head[2]), 0.325, 0.07, "metal", IRON, spin=22.5, grain=False)
    # ---- the windlass: a drum on two cheeks, two coils of rope, a ratchet
    for sx in (-1, 1):
        m.box((sx * 0.80, WINCH[1], (SILL_TOP + WINCH[2] + 0.26) * 0.5), (0.18, 0.40, WINCH[2] + 0.26 - SILL_TOP), "wood", tint=wt(r, 0.9), grain=True, ground=1.0)
        C.plate(m, (sx * 0.80, WINCH[1], WINCH[2] + 0.275), (0.20, 0.44, 0.04), bolts=((0.0, -0.14), (0.0, 0.14)), axis=2)
        C.plate(m, (sx * 0.905, WINCH[1], WINCH[2]), (0.03, 0.28, 0.28), axis=0, out=sx)
    C.drum(m, WINCH, 0.15, 1.50, "wood_dark", wt(r, 0.64))
    for sx in (-1, 1):
        C.drum(m, WINCH + (sx * 0.36, 0, 0), WINCH_R, 0.40, "rope", (0.95, 0.95, 0.95), spin=22.5, grain=False)
        for k in range(4):
            C.drum(m, WINCH + (sx * (0.21 + 0.10 * k), 0, 0), WINCH_R + 0.016, 0.03, "rope", (0.72, 0.70, 0.66), spin=22.5, grain=False)
    C.drum(m, WINCH, WINCH_R - 0.04, 0.22, "rope", (0.9, 0.9, 0.9), grain=False)
    C.drum(m, WINCH + (0.64, 0, 0), 0.24, 0.06, "metal", IRON, spin=22.5, grain=False)
    m.box(WINCH + (CRANK_X + 0.10, 0, 0), (0.30, 0.10, 0.10), "metal", tint=IRON, ground=1.0)                 # the axle's end, where the crank sits
    m.box(LEVER + (0, 0, 0.03), (0.13, 0.24, 0.06), "metal", tint=IRON, ground=1.0)                           # the lever's bracket
    # ---- at the front: a barrel and a crate on the left, the cradle of boulders on the right
    bx, by = 1.22, -1.35
    for k, a in enumerate((0, 45, 90, 135)):
        m.box((bx, by, 0.10 + 0.40), (0.70 - 0.004 * k, 0.70 * 0.4142, 0.80), "plank", R=rot_z(a), tint=wt(r, 0.86 - 0.05 * (k % 2)), grain=False, ground=0.95)
        for z in (0.26, 0.74):
            m.box((bx, by, z), (0.76 - 0.004 * k, 0.76 * 0.4142, 0.07), "metal", R=rot_z(a + 22.5), tint=IRON, ground=1.0)
        m.box((bx, by, 0.905), (0.60 - 0.004 * k, 0.60 * 0.4142, 0.03), "wood_dark", R=rot_z(a), tint=wt(r, 0.6), ground=1.0, edges=False)
    cx, cy, cs = 1.55, -0.42, 0.56
    m.box((cx, cy, 0.10 + cs * 0.5), (cs, cs, cs), "plank", R=rot_z(12), tint=wt(r, 0.9), grain=True, ground=0.95)
    for (dx, dy) in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
        p = rot_z(12) @ np.array([dx * (cs * 0.5 - 0.02), dy * (cs * 0.5 - 0.02), 0])
        m.box((cx + p[0], cy + p[1], 0.10 + cs * 0.5), (0.09, 0.09, cs + 0.03), "wood_dark", R=rot_z(12), tint=wt(r, 0.62), grain=True, ground=1.0)
    # the cradle: a low box of timber on two skids that stand out from the base, one boulder waiting in it (its own
    # part, PileStone: gone while the crewman carries it to the bucket)
    pw = pd = CRADLE
    for sy in (-0.45, 0.45):
        m.box((PILE[0] + 0.30, PILE[1] + sy, 0.14), (pw + 0.70, 0.20, 0.09), "wood_dark", tint=wt(r, 0.62), grain=True, ground=0.95)
    m.box(PILE + (0, 0, -0.07), (pw, pd, 0.10), "plank", tint=wt(r, 0.74), grain=True, ground=1.0)
    for sx in (-1, 1):
        m.box(PILE + (sx * (pw * 0.5 - 0.05), 0, 0.10), (0.10, pd, 0.30), "wood_dark", tint=wt(r, 0.68), grain=True, ground=1.0)
    for sy in (-1, 1):
        m.box(PILE + (0, sy * (pd * 0.5 - 0.05), 0.10), (pw - 0.20, 0.10, 0.30), "wood_dark", tint=wt(r, 0.72), grain=True, ground=1.0)
    for sx in (-1, 1):
        for sy in (-1, 1):
            m.box(PILE + (sx * (pw * 0.5 - 0.05), sy * (pd * 0.5 - 0.05), 0.12), (0.13, 0.13, 0.36), "metal", tint=IRON, ground=1.0)
    return m


def build_arm():
    """The arm in its own frame: the drum's axis at the origin, lying level, pointing back (+Y)."""
    m = Mesh(NAME + "_Arm", seed=942)
    r = m.rng
    C.beam(m, (0, -0.75, 0), (0, ARM_REACH - BUCKET_IN + 0.07, 0), 0.24, 0.27, "wood", wt(r, 0.98))
    m.box((0, -0.76, 0), (0.30, 0.11, 0.33), "metal", tint=IRON, ground=1.0)
    C.drum(m, (0, 0, 0), 0.345, 0.34, "rope", (0.95, 0.95, 0.95), spin=22.5, grain=False)
    for k in (-1.5, -0.5, 0.5, 1.5):
        C.drum(m, (k * 0.085, 0, 0), 0.36, 0.03, "rope", (0.72, 0.70, 0.66), spin=22.5, grain=False)
    for y in (-0.46, 0.46, 0.57, 1.02, 1.13):         # (the lashings)
        m.box((0, y, 0), (0.31, 0.09, 0.34), "rope", tint=(0.92, 0.92, 0.92) if y not in (0.57, 1.13) else (0.74, 0.72, 0.68), ground=1.0, edges=False)
    C.plate(m, (0, 1.55, 0), (0.30, 0.12, 0.33), bolts=((0.0, 0.0),), axis=2)
    for y in (ROPE_ON_ARM - 0.07, ROPE_ON_ARM + 0.07):
        m.box((0, y, 0), (0.32, 0.11, 0.35), "rope", tint=(0.95, 0.95, 0.95) if y < ROPE_ON_ARM else (0.76, 0.74, 0.7), ground=1.0, edges=False)
    C.plate(m, (0, ARM_REACH - BUCKET_OUT - 0.10, 0), (0.30, 0.11, 0.33), bolts=((0.0, 0.0),), axis=2)
    # the bucket: a bowl of boards stepping out towards its rim, iron straps at its corners; wide enough for the
    # boulder (1.33 m) to lie in it, on a yoke of timber and iron under its floor
    b = np.array([0.0, ARM_REACH, 0.0])
    floor = 2 * BUCKET_IN - 0.14
    m.box(b + (0, 0, -0.03), (0.62, floor + 0.10, 0.10), "wood_dark", tint=wt(r, 0.70), grain=True, ground=1.0)
    for sy in (-1, 1):
        m.box(b + (0, sy * (BUCKET_IN - 0.22), -0.04), (floor - 0.10, 0.16, 0.10), "wood_dark", tint=wt(r, 0.66), grain=True, ground=1.0)
        m.box(b + (0, sy * (BUCKET_IN - 0.22), -0.095), (0.34, 0.18, 0.03), "metal", tint=IRON, ground=1.0)
    m.box(b + (0, 0, 0.02), (floor, floor, 0.12), "plank", tint=wt(r, 0.80), grain=True, ground=1.0)
    for (half, z0, z1, tn) in ((BUCKET_IN, 0.04, 0.34, 0.9), (BUCKET_OUT, 0.28, 0.58, 0.98)):
        zc, zh = (z0 + z1) * 0.5, z1 - z0
        for sy in (-1, 1):
            m.box(b + (0, sy * (half - 0.045), zc), (2 * half, 0.09, zh), "plank", tint=wt(r, tn), grain=True, ground=1.0)
        for sx in (-1, 1):
            m.box(b + (sx * (half - 0.045), 0, zc), (0.09, 2 * half - 0.18, zh), "plank", tint=wt(r, tn - 0.04), grain=True, ground=1.0)
    for sx in (-1, 1):
        for sy in (-1, 1):
            m.box(b + (sx * (BUCKET_OUT - 0.01), sy * (BUCKET_OUT - 0.01), 0.41), (0.11, 0.11, 0.38), "metal", tint=IRON, ground=1.0)
            C.bolt(m, b + (sx * (BUCKET_OUT + 0.04), sy * (BUCKET_OUT - 0.01), 0.45), s=0.06, axis=0, out=sx)
        # an iron band along each side's rim
        m.box(b + (sx * (BUCKET_OUT - 0.045), 0, 0.59), (0.10, 2 * BUCKET_OUT - 0.24, 0.03), "metal", tint=IRON, ground=1.0)
    m.box(b + (0, 0, 0.10), (floor - 0.08, floor - 0.08, 0.04), "stone_dark", tint=(0.4, 0.38, 0.37), ground=1.0, edges=False)
    return m


BUCKET_LOAD = np.array([0.0, ARM_REACH, 0.10 + BOULDER * 0.5 - 0.06])       # the boulder's middle, lying in the bucket (the arm's frame)


def build_stone():
    m = Mesh(NAME + "_Stone", seed=943)
    boulder_into(m, BUCKET_LOAD, m.rng, coals=False)
    return m


def build_pile_stone():
    """The boulder waiting in the cradle; origin: its middle."""
    m = Mesh(NAME + "_PileStone", seed=948)
    boulder_into(m, (0, 0, 0), m.rng, coals=False)
    return m


FRAGMENTS = 5


def build_fragment(k):
    """A piece of the boulder as it bursts (UVLSiege's shatter): a blocky lump or two of the pitch-black stone with
    coals glowing on it, about a third of the boulder across; origin: its middle. Five of them, each its own shape."""
    m = Mesh("%s_Frag%d" % (NAME, k + 1), seed=960 + k)
    r = m.rng
    s = BOULDER
    lumps = (((0, 0, 0, 0.36), (0.13, 0.08, 0.06, 0.22)),
             ((0, 0, 0, 0.30), (-0.12, 0.10, -0.05, 0.20), (0.10, -0.08, 0.10, 0.16)),
             ((0, 0, 0, 0.26), (0.11, 0.0, 0.08, 0.18)),
             ((0, 0, 0, 0.22),),
             ((0, 0, 0, 0.18), (0.08, 0.06, -0.04, 0.12)))[k]
    for (x, y, z, d) in lumps:
        size3 = np.array([d, d, d * 0.92]) * s
        n = np.maximum(2, np.round(size3 / (0.15 * s)).astype(int))
        occ = np.ones(tuple(n), bool)
        sl = tuple((slice(n[i] - 1, n[i]) if r.random() < 0.6 else slice(0, 1)) for i in range(3))
        occ[sl] = False
        m.lump(occ, size3 / n, -size3 * 0.5, "stone_dark", R=rot_z(r.uniform(0, 90)) @ rot_x(r.uniform(-18, 18)), pos=np.array([x, y, z]) * s,
               tint=np.asarray(PITCH) * r.uniform(0.85, 1.15), ground=1.0)
    d0 = lumps[0][3]
    # (its coals are big for its size: at the overhead camera's distance a piece must read as burning, not as a black cube)
    for (x, y, z, d) in ((0.46, 0.1, 0.1, 0.52), (-0.46, -0.1, 0.0, 0.46), (0.1, 0.46, -0.1, 0.46), (0.0, -0.1, 0.46, 0.50), (-0.1, 0.1, -0.46, 0.44))[:4 + (k % 2)]:
        m.box(np.array([x, y, z]) * d0 * s, (d * d0 * s,) * 3, "ember", R=rot_z(r.uniform(0, 90)), ground=1.0, edges=False, moss=float(r.random()))
    return m


def build_embers():
    m = Mesh(NAME + "_Embers", seed=944)
    coals_into(m, BUCKET_LOAD, m.rng)
    return m


def build_ball(name, seed, coals):
    m = Mesh(name, seed=seed)
    boulder_into(m, (0, 0, 0), m.rng, coals=coals)
    return m


def build_rope():
    m = Mesh(NAME + "_Rope", seed=945)
    for k in range(8):
        m.box((0, 0, (k + 0.5) / 8.0), (0.07, 0.07, 1.0 / 8.0), "rope", tint=(0.96, 0.96, 0.96) if k % 2 else (0.74, 0.72, 0.68), ground=1.0, edges=False)
    return m


CRANK_GRIP = np.array([-0.26, 0.0, CRANK_R])


def build_crank():
    """The crank, its throw standing UP from the windlass's axis (the origin); the grip stands out to the right (-X)."""
    m = Mesh(NAME + "_Crank", seed=946)
    r = m.rng
    m.box((-0.03, 0, 0), (0.08, 0.17, 0.17), "metal", tint=IRON, ground=1.0)
    m.box((-0.03, 0, CRANK_R * 0.5), (0.07, 0.10, CRANK_R + 0.11), "metal", tint=IRON, ground=1.0)
    C.bolt(m, (-0.07, 0, 0), s=0.08, axis=0, out=-1)
    m.box((-0.26, 0, CRANK_R), (0.42, 0.09, 0.09), "wood", tint=wt(r, 0.84), grain=True, ground=1.0)
    m.box((-0.475, 0, CRANK_R), (0.015, 0.11, 0.11), "metal", tint=IRON, ground=1.0)
    return m


LEVER_GRIP = np.array([0.0, 0.0, LEVER_LEN - 0.10])


def build_lever():
    m = Mesh(NAME + "_Lever", seed=947)
    r = m.rng
    m.box((0, 0, 0.08), (0.10, 0.13, 0.16), "metal", tint=IRON, ground=1.0)
    m.box((0, 0, LEVER_LEN * 0.5 + 0.06), (0.09, 0.09, LEVER_LEN - 0.12), "wood_dark", tint=wt(r, 0.72), grain=True, ground=1.0)
    m.box((0, 0, LEVER_LEN - 0.10), (0.10, 0.11, 0.20), "rope", tint=(0.9, 0.9, 0.9), ground=1.0, edges=False)
    m.box((0, 0, LEVER_LEN + 0.015), (0.105, 0.125, 0.04), "metal", tint=IRON, ground=1.0)
    return m


def parts():
    out = {}
    out["Chassis"] = (build_chassis(), np.zeros(3), "")
    out["Arm"] = (build_arm(), PIVOT, "Chassis")
    out["Stone"] = (build_stone(), PIVOT, "Arm")
    out["Embers"] = (build_embers(), PIVOT, "Arm")
    out["Bucket"] = (None, PIVOT + BUCKET_LOAD, "Arm")
    out["RopeTie"] = (None, PIVOT + (0, ROPE_ON_ARM, -0.15), "Arm")
    out["Rope"] = (build_rope(), WINCH + (0, 0, WINCH_R - 0.03), "Chassis")
    crank_at = WINCH + (CRANK_X, 0, 0)
    out["Crank"] = (build_crank(), crank_at, "Chassis")
    out["CrankGrip"] = (None, crank_at + CRANK_GRIP, "Crank")
    out["Lever"] = (build_lever(), LEVER + (0, 0, 0.06), "Chassis")
    out["LeverGrip"] = (None, LEVER + (0, 0, 0.06) + LEVER_GRIP, "Lever")
    out["Pile"] = (None, PILE + (0.0, 0.0, BOULDER * 0.5 - 0.02), "Chassis")
    out["PileStone"] = (build_pile_stone(), PILE + (0.0, 0.0, BOULDER * 0.5 - 0.02), "Chassis")
    out["StandCrank"] = (None, STAND_CRANK, "")
    out["StandPile"] = (None, STAND_PILE, "")
    out["StandLoad"] = (None, STAND_LOAD, "")
    out["Shot"] = (build_ball(NAME + "_Shot", 950, coals=False), PILE + (0.0, 0.0, BOULDER * 0.5 - 0.02), "")
    return out


def posed(ps, arm=REST, crank=0.0, lever=-12.0, skip=("Shot",)):
    whole = Mesh("posed")
    for key, (mesh, pivot, parent) in ps.items():
        if mesh is None or key in skip:
            continue
        R, pos = np.eye(3), np.asarray(pivot, np.float64)
        if key in ("Arm", "Stone", "Embers"):
            R, pos = rot_x(arm), PIVOT
        elif key == "Rope":
            tie = PIVOT + rot_x(arm) @ np.array([0, ROPE_ON_ARM, -0.15])
            d = tie - pos
            L = float(np.linalg.norm(d))
            z = d / L
            y = np.cross(z, np.array([1.0, 0, 0]))
            y /= np.linalg.norm(y)
            R = np.stack([np.cross(y, z), y, z], axis=1) @ np.diag([1, 1, L])
        elif key == "Crank":
            R = rot_x(crank)
        elif key == "Lever":
            R = rot_x(lever)
        whole.add(mesh, pos=pos, R=R)
    return whole


def export_all():
    os.makedirs(OUT, exist_ok=True)
    ps = parts()
    meta, quads = {}, 0
    for key, (mesh, pivot, parent) in ps.items():
        entry = dict(mesh="", pivot=[round(float(v), 5) for v in pivot], parent=parent)
        if mesh is not None:
            mesh.export(OUT, extra=dict(part=key, pivot=entry["pivot"]))
            entry["mesh"] = mesh.name
            quads += mesh.count()
            print("  %-10s %5d quads  %s" % (key, mesh.count(), ",".join(sorted(s for s in mesh.q if mesh.q[s]))))
        meta[key] = entry
    ball = build_ball(NAME + "_Boulder", 951, coals=True)
    ball.export(OUT)
    frags = [build_fragment(k) for k in range(FRAGMENTS)]
    for f in frags:
        f.export(OUT)
    rig = dict(height=HEIGHT, radius=RADIUS, mesh_yaw=-90.0, stride=2.5, kind="machine",
               parts=dict([("Body", dict(mesh="", pivot=[0.0, 0.0, 0.6], parent="")), ("Chest", dict(mesh="", pivot=[0.0, 0.0, 1.2], parent="Body"))] + list(meta.items())),
               arm=dict(rest=REST, cocked=COCKED, loosed=LOOSED, reach=ARM_REACH), rope=dict(length=1.0, on_arm=ROPE_ON_ARM), crank_radius=CRANK_R,
               boulder=BOULDER, table_radius=TABLE_R, shot=ball.name, fragments=[f.name for f in frags])
    with open(os.path.join(OUT, NAME + "Engine.json"), "w") as f:
        json.dump(rig, f, indent=1)
    print("%s: %d parts, %d quads; the rig: %s" % (NAME, len(meta), quads, os.path.join(OUT, NAME + "Engine.json")))
    return ps


def preview(ps):
    import rdpreview as P
    P.TEXDIR = arg("--tex", os.path.join(ROOT, "SourceArt", "Redesign", "Textures"))
    P.SLOT_TEX["cloth"] = "paint"
    P.SLOT_TEX["ember"] = "glow"
    folder = arg("--previews", os.path.join(OUT, "Previews"))
    os.makedirs(folder, exist_ok=True)
    tip = lambda deg: PIVOT + rot_x(deg) @ BUCKET_LOAD                 # the boulder's middle with the arm at that angle
    for tag, arm, pos, look, fov in (("rest", REST, (-9.4, 9.9, 7.2), (0, 0.6, 1.9), 30.0), ("cocked", COCKED, (-9.4, 9.9, 7.2), (0, 0.6, 1.5), 30.0),
                                     ("loosed", LOOSED, (-11.5, -1.0, 3.6), (0, 0.2, 2.2), 30.0),
                                     ("bucket_rest", REST, tuple(tip(REST) + (-3.6, 3.0, 1.5)), tuple(tip(REST)), 34.0),
                                     ("bucket_cocked", COCKED, tuple(tip(COCKED) + (-3.4, 2.6, 2.4)), tuple(tip(COCKED)), 34.0),
                                     ("bucket_side", COCKED, tuple(tip(COCKED) + (-5.0, 0.0, 0.3)), tuple(tip(COCKED)), 30.0),
                                     ("top", COCKED, (0.0, 0.01, 16.0), (0, 0, 0), 30.0)):
        whole = posed(ps, arm=arm, skip=("Shot",) + (("Stone", "Embers") if tag == "loosed" else ()))
        cam = P.camera(pos, look, fov, (1100, 800))
        P.render([whole], cam, os.path.join(folder, "engine_%s.png" % tag))
        print("preview:", os.path.join(folder, "engine_%s.png" % tag))


if __name__ == "__main__":
    PS = export_all()
    if "--preview" in ARGS:
        preview(PS)
