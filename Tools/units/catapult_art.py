#!/usr/bin/env python3
"""The catapult of the redesign (the owner's picture of 9 Dec 2026: a torsion engine on a tower): its parts, its rig.

    Tools/.venv/Scripts/python.exe -I Tools/units/catapult_art.py [--out <SourceArt/Units/Catapult>] [--tex <SourceArt/Redesign/Textures>] [--preview]

Built with the redesign's kit (Tools/redesign/rdkit.py: boxes of any size and turn, 32 texels a metre, the materials
MI_RD_*), so it reads as the new world's timber does. A chunky A-frame on a timber base with iron plates and bolts, a
torsion drum between the frames' heads with the throwing arm through it (lashed with rope), a bucket of blocky stones,
a windlass with two coils of rope and a crank, a release lever, a transom to push it by with a crate of shot, four
solid wheels with iron tyres, a pennant and an apron in the side's colour (slot "cloth": MI_Cat_cloth, the enemy's
twin red); the coals in the shot are slot "ember" (MI_Cat_ember: they glow orange and flicker).

It is cut into the rigid parts the engine moves (UVLCatapultCombat, VLCatapult.*). Each part's mesh has its origin at
its joint. Art axes: metres, +X the machine's LEFT, +Y its BACK (it faces -Y, as every unit is modelled), +Z up; the
origin is the middle of its footprint on the ground.

  Chassis     the base, the A-frames, the torsion drum, the windlass, the transom, the crate
  Arm         the throwing arm and its bucket, lying level and pointing back; origin: the drum's axis
  Stone       the shot in the bucket (hidden while the bucket is empty); origin: the arm's
  Embers      glowing coals among the shot (shown once it is lit); origin: the arm's
  Rope        1 m of rope standing on the windlass; the engine aims it at the arm and stretches it
  Crank       the windlass's crank (turns about the machine's side axis); origin: the windlass's axis
  Lever       the release lever (tips back when it is pulled); origin: its foot
  Pennant     the side's pennant on its pole (it swings a little about the pole); origin: the pole
  WheelFL/FR/RL/RR   a wheel each; origin: its axle
  Shot        the shot in the crewman's hands while he loads; origin: its middle
  SM_Catapult_Fireball   the shot in flight (a ball of pitch-black stones with coals in it); origin: its middle

Joints without a mesh, for the engine and the crewman's hands (read from the rig: nothing is typed twice):
  CrankGrip (on Crank), LeverGrip (on Lever), Bucket (on Arm: where the shot lies), RopeTie (on Arm),
  PushL / PushR (the transom, where his hands push), Crate (where he takes the shot from),
  StandCrank (where he stands to wind and to pull the lever), StandRear (where he stands to push and to load)

SM_Catapult.json is the rig in the troops' format, with the crewman's parts added by Tools/ue/import_catapult.py.
"""
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "redesign"))
import rdkit as K
from rdkit import Mesh, T, rot_x, rot_y, rot_z

ARGS = sys.argv[1:]
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))


def arg(name, default):
    return ARGS[ARGS.index(name) + 1] if name in ARGS else default


OUT = arg("--out", os.path.join(ROOT, "SourceArt", "Units", "Catapult"))
TEXDIR = arg("--tex", os.path.join(ROOT, "SourceArt", "Redesign", "Textures"))
NAME = "SM_Catapult"

# ---------------------------------------------------------------------------------------------- the numbers (metres)
WHEEL_R, WHEEL_T = 0.40, 0.14
WHEEL_X, WHEEL_Y = 0.92, 0.85
SILL_X, SILL_W, SILL_H, SILL_Z = 0.58, 0.24, 0.24, 0.62          # the two long timbers of the base
SILL_TOP = SILL_Z + SILL_H * 0.5
HALF_LEN = 1.45
PIVOT = np.array([0.0, -0.30, 1.60])                              # the torsion drum's axis: the arm swings on it
ARM_REACH = 1.75                                                  # axis -> the middle of the bucket
ROPE_ON_ARM = 1.25                                                # axis -> where the windlass's rope is tied
EASE, COCKED, LOOSED = 30.0, -6.0, 78.0                           # the arm's angles: degrees up from level, pointing back
WINCH = np.array([0.0, 1.15, 1.02])                               # the windlass's axis
WINCH_R = 0.17                                                    # its coils of rope
CRANK_X = -0.64                                                   # the crank's hub (the right side)
CRANK_R = 0.20                                                    # the crank's throw
LEVER = np.array([-0.625, 1.30, SILL_TOP])                         # the release lever's foot
LEVER_LEN = 0.58
TRANSOM = np.array([0.0, 1.62, 1.05])                             # the bar it is pushed by
CRATE = np.array([0.0, 1.50, 0.80])
STAND_CRANK = np.array([-0.92, 1.53, 0.0])
STAND_REAR = np.array([0.0, 1.86, 0.0])
POLE = np.array([SILL_X, PIVOT[1], 1.74])                         # the pennant's pole (the left frame's head)
HEIGHT, RADIUS = 2.0, 0.8                                         # the capsule the engine walks it with

IRON = (0.60, 0.59, 0.60)
BOLT = (1.05, 1.03, 1.0)
PITCH = (0.50, 0.47, 0.46)
GREEN = (1.0, 1.0, 1.0)                                           # (the cloth: its colour is the material's, MI_Cat_cloth: red on the enemy's)
GREEN_D = (0.66, 0.66, 0.66)


def wt(r, base=0.92, var=0.08, warm=0.04):
    b = base * (1.0 + r.uniform(-var, var))
    w = r.uniform(-warm, warm)
    return np.clip(np.array([b * (1 + w), b, b * (1 - w * 1.5)]), 0, 1)


def frame(p0, p1, up=(0, 0, 1)):
    p0, p1 = np.asarray(p0, np.float64), np.asarray(p1, np.float64)
    d = p1 - p0
    L = float(np.linalg.norm(d))
    x = d / L
    y = np.cross(np.asarray(up, np.float64), x)
    if np.linalg.norm(y) < 1e-6:
        y = np.cross(np.array([0.0, 1.0, 0.0]), x)
    y = y / np.linalg.norm(y)
    return np.stack([x, y, np.cross(x, y)], axis=1), L, (p0 + p1) * 0.5


def beam(m, p0, p1, w, h, slot="wood", tint=(1, 1, 1), up=(0, 0, 1), extend=0.0):
    R, L, mid = frame(p0, p1, up)
    m.box(mid, (L + 2 * extend, w, h), slot, R=R, tint=tint, grain=True, ground=1.0)


def drum(m, c, r, length, slot, tint=(1, 1, 1), spin=0.0, grain=True):
    """An eight-sided drum along X: four slabs turned 0, 45, 90, 135 degrees."""
    d = 2.0 * r
    for k, a in enumerate((0, 45, 90, 135)):
        # (each slab a hair shorter than the last: no two end faces in one plane)
        m.box(c, (length - 0.004 * k, d, d * 0.4142), slot, R=rot_x(a + spin), tint=np.asarray(tint) * (1.0 - 0.04 * (k % 2)), grain=grain, ground=1.0)


def bolt(m, c, s=0.05, axis=0, out=1.0):
    size = [s, s, s]
    size[axis] = 0.03
    c = np.asarray(c, np.float64).copy()
    c[axis] += out * 0.015
    m.box(c, size, "metal", tint=BOLT, ground=1.0, edges=False)


def plate(m, c, size, bolts=(), axis=0, out=1.0):
    """An iron plate on a joint, with its bolts standing out of it (bolts: offsets in the plate's plane)."""
    m.box(c, size, "metal", tint=IRON, ground=1.0)
    c = np.asarray(c, np.float64)
    others = [a for a in range(3) if a != axis]
    for (u, v) in bolts:
        p = c.copy()
        p[axis] += out * size[axis] * 0.5
        p[others[0]] += u
        p[others[1]] += v
        bolt(m, p, axis=axis, out=out)


def chip(m, c, size, r, slot="stone_dark", tint=PITCH, R=None):
    """A blocky stone: a lump of 3 or 4 cells a side with a corner or two bitten out."""
    size = np.asarray(size, np.float64)
    n = np.maximum(2, np.round(size / 0.07).astype(int))
    occ = np.ones(tuple(n), bool)
    for _ in range(2):
        sl = tuple((slice(n[i] - 1, n[i]) if r.random() < 0.6 else slice(0, 1)) for i in range(3))
        occ[sl] = False
    m.lump(occ, size / n, -size * 0.5, slot, R=R, pos=c, tint=np.asarray(tint) * r.uniform(0.85, 1.15), ground=1.0)


# ---------------------------------------------------------------------------------------------- the parts
def build_chassis():
    m = Mesh(NAME + "_Chassis", seed=901)
    r = m.rng
    # ---- the base: two sills, three cross beams standing a little out of them, a deck of boards at the back
    for sx in (-1, 1):
        m.box((sx * SILL_X, 0, SILL_Z), (SILL_W, 2 * HALF_LEN, SILL_H), "wood", tint=wt(r, 0.9), grain=True, ground=0.92, top="wood")
        for sy in (-1, 1):
            m.box((sx * SILL_X, sy * HALF_LEN, SILL_Z), (SILL_W - 0.02, 0.012, SILL_H - 0.02), "wood_end", tint=wt(r, 0.86), ground=1.0, edges=False)
    for y, w in ((-1.30, 0.22), (1.30, 0.22), (-0.30, 0.20)):
        m.box((0, y, SILL_Z - 0.01), (2 * SILL_X + SILL_W + 0.14, w, SILL_H - 0.02), "wood_dark", tint=wt(r, 0.8), grain=True, ground=1.0)
        for sx in (-1, 1):
            m.box((sx * (SILL_X + SILL_W * 0.5 + 0.07), y, SILL_Z - 0.01), (0.012, w - 0.02, SILL_H - 0.04), "wood_end", tint=wt(r, 0.8), ground=1.0, edges=False)
    y = 0.05
    while y < 1.18:
        w = 0.19 + 0.045 * int(r.integers(0, 3))
        w = min(w, 1.19 - y)
        m.box((r.uniform(-0.01, 0.01), y + w * 0.5, SILL_TOP - 0.05), (2 * SILL_X - SILL_W + 0.02, w - 0.012, 0.06), "plank", tint=wt(r, 0.9, 0.1), grain=True, ground=1.0)
        y += w
    # the corners: iron angle plates, bolted
    for sx in (-1, 1):
        for sy in (-1, 1):
            cx, cy = sx * SILL_X, sy * 1.30
            plate(m, (cx, cy, SILL_TOP + 0.015), (0.30, 0.30, 0.03), bolts=((-0.08, -0.08), (0.08, 0.08), (-0.08, 0.08), (0.08, -0.08)), axis=2)
            plate(m, (sx * (SILL_X + SILL_W * 0.5 + 0.015), cy, SILL_Z), (0.03, 0.34, 0.20), bolts=((-0.10, 0.0), (0.10, 0.0)), axis=0, out=sx)
    # ---- the axles and their bearing blocks
    for sy in (-1, 1):
        m.box((0, sy * WHEEL_Y, WHEEL_R), (2 * WHEEL_X + WHEEL_T + 0.10, 0.12, 0.12), "wood_dark", tint=wt(r, 0.66), grain=True, ground=1.0)
        for sx in (-1, 1):
            m.box((sx * SILL_X, sy * WHEEL_Y, SILL_Z - SILL_H * 0.5 - 0.02), (SILL_W + 0.04, 0.24, 0.10), "wood_dark", tint=wt(r, 0.74), grain=True, ground=1.0)
            plate(m, (sx * (SILL_X + SILL_W * 0.5 + 0.035), sy * WHEEL_Y, SILL_Z - 0.10), (0.03, 0.20, 0.16), bolts=((-0.06, 0.04), (0.06, 0.04)), axis=0, out=sx)
    # ---- the A-frames: two raking legs a side, their heads crossed and capped in iron, a tie half way up
    head = PIVOT.copy()
    for sx in (-1, 1):
        x = sx * SILL_X
        front, rear = np.array([x, -1.02, SILL_TOP - 0.02]), np.array([x, 0.42, SILL_TOP - 0.02])
        top = np.array([x, head[1], head[2]])
        for foot, tn in ((front, 0.93), (rear, 0.88)):
            d = (top - foot) / np.linalg.norm(top - foot)
            beam(m, foot, top + d * 0.20, 0.20, 0.19, "wood", wt(r, tn), up=(sx, 0, 0))
            plate(m, (x + sx * 0.115, foot[1] + d[1] * 0.10, SILL_TOP + 0.07), (0.03, 0.30, 0.18), bolts=((-0.08, 0.0), (0.08, 0.0)), axis=0, out=sx)
            m.box((x, foot[1], SILL_TOP + 0.03), (0.26, 0.34, 0.06), "metal", tint=IRON, ground=1.0)
        t = 0.48
        a, b = front + (top - front) * t, rear + (top - rear) * t
        beam(m, a + (sx * 0.13, 0, 0), b + (sx * 0.13, 0, 0), 0.07, 0.15, "wood_dark", wt(r, 0.78), up=(sx, 0, 0), extend=0.10)
        for p in (a, b):
            bolt(m, (x + sx * 0.165, p[1], p[2]), s=0.06, axis=0, out=sx)
        # the head: an iron cheek plate the drum's axle goes through
        plate(m, (x + sx * 0.115, head[1], head[2]), (0.03, 0.40, 0.40), bolts=((-0.13, -0.13), (0.13, -0.13), (-0.13, 0.13), (0.13, 0.13)), axis=0, out=sx)
        m.box((x + sx * 0.16, head[1], head[2]), (0.06, 0.16, 0.16), "wood_end", tint=wt(r, 0.8), ground=1.0)
    # ---- the torsion drum between the heads: dark timber in iron hoops (the arm goes through its middle)
    for sx in (-1, 1):
        drum(m, (sx * 0.31, head[1], head[2]), 0.18, 0.34, "wood_dark", wt(r, 0.72), spin=22.5)
        for bx in (0.18, 0.31, 0.44):
            drum(m, (sx * bx, head[1], head[2]), 0.195, 0.055, "metal", IRON, spin=22.5, grain=False)
    # ---- the windlass: a drum on two cheeks, two coils of rope, a ratchet wheel
    for sx in (-1, 1):
        m.box((sx * 0.51, WINCH[1], (SILL_TOP + WINCH[2] + 0.18) * 0.5), (0.12, 0.26, WINCH[2] + 0.18 - SILL_TOP), "wood", tint=wt(r, 0.9), grain=True, ground=1.0)
        plate(m, (sx * 0.51, WINCH[1], WINCH[2] + 0.195), (0.14, 0.30, 0.03), bolts=((0.0, -0.09), (0.0, 0.09)), axis=2)
        plate(m, (sx * 0.58, WINCH[1], WINCH[2]), (0.02, 0.18, 0.18), axis=0, out=sx)
    drum(m, WINCH, 0.11, 0.94, "wood_dark", wt(r, 0.7))
    for sx in (-1, 1):
        drum(m, WINCH + (sx * 0.21, 0, 0), WINCH_R, 0.24, "rope", (0.95, 0.95, 0.95), spin=22.5, grain=False)
        for k in range(3):
            drum(m, WINCH + (sx * (0.13 + 0.08 * k), 0, 0), WINCH_R + 0.012, 0.022, "rope", (0.72, 0.70, 0.66), spin=22.5, grain=False)
    drum(m, WINCH, WINCH_R - 0.03, 0.14, "rope", (0.9, 0.9, 0.9), grain=False)
    drum(m, WINCH + (0.40, 0, 0), 0.165, 0.04, "metal", IRON, spin=22.5, grain=False)                 # the ratchet
    m.box(WINCH + (CRANK_X + 0.02, 0, 0), (0.12, 0.07, 0.07), "metal", tint=IRON, ground=1.0)           # the axle's end, where the crank sits
    # the lever's bracket
    m.box(LEVER + (0, 0, 0.02), (0.085, 0.16, 0.04), "metal", tint=IRON, ground=1.0)
    # ---- the transom it is pushed by, on two raking stays; a crate of shot hung in it
    for sx in (-1, 1):
        beam(m, (sx * 0.42, 1.30, SILL_TOP - 0.03), (sx * 0.42, TRANSOM[1], TRANSOM[2]), 0.09, 0.09, "wood_dark", wt(r, 0.76), up=(sx, 0, 0), extend=0.03)
    m.box(TRANSOM, (1.06, 0.085, 0.085), "wood", tint=wt(r, 0.86), grain=True, ground=1.0)
    for sx in (-1, 1):
        m.box(TRANSOM + (sx * 0.42, 0, 0), (0.11, 0.105, 0.105), "metal", tint=IRON, ground=1.0)
        m.box(TRANSOM + (sx * 0.535, 0, 0), (0.012, 0.07, 0.07), "wood_end", tint=wt(r, 0.8), ground=1.0, edges=False)
    cw, cd, ch = 0.46, 0.30, 0.22
    c0 = CRATE - (0, 0, ch * 0.5)
    m.box(c0 + (0, 0, 0.02), (cw, cd, 0.04), "plank", tint=wt(r, 0.8), grain=True, ground=1.0)
    for sy in (-1, 1):
        m.box(c0 + (0, sy * (cd * 0.5 - 0.02), ch * 0.5), (cw, 0.04, ch), "plank", tint=wt(r, 0.86), grain=True, ground=1.0)
    for sx in (-1, 1):
        m.box(c0 + (sx * (cw * 0.5 - 0.02), 0, ch * 0.5), (0.04, cd - 0.08, ch), "plank", tint=wt(r, 0.82), grain=True, ground=1.0)
        m.box(c0 + (sx * (cw * 0.5 + 0.012), 0, ch * 0.5), (0.025, 0.08, ch + 0.02), "metal", tint=IRON, ground=1.0)
    for (dx, dy, s) in ((-0.11, 0.02, 0.17), (0.10, -0.03, 0.16), (0.0, 0.06, 0.13)):
        chip(m, c0 + (dx, dy, 0.04 + s * 0.5 + (0.06 if s < 0.14 else 0.0)), (s, s, s * 0.9), r, R=rot_z(r.uniform(0, 90)))
    # ---- the pennant's pole and the apron on the front beam (the side's colour)
    m.box(POLE + (0, 0, 0.36), (0.05, 0.05, 0.86), "wood_dark", tint=wt(r, 0.7), grain=True, ground=1.0)
    m.box(POLE + (0, 0, 0.81), (0.08, 0.08, 0.06), "metal", tint=BOLT, ground=1.0)
    ay, az = -1.30 - 0.118, SILL_Z - 0.01
    m.box((0, ay, az + 0.09), (0.50, 0.03, 0.04), "wood_dark", tint=wt(r, 0.7), grain=True, ground=1.0)
    m.box((0, ay - 0.004, az - 0.10), (0.44, 0.02, 0.34), "cloth", tint=GREEN, ground=1.0, edges=False)
    for sx in (-1, 1):
        m.box((sx * 0.15, ay - 0.004, az - 0.31), (0.14, 0.02, 0.09), "cloth", tint=GREEN, ground=1.0, edges=False)
        m.box((sx * 0.205, ay - 0.009, az - 0.125), (0.03, 0.02, 0.39), "cloth", tint=GREEN_D, ground=1.0, edges=False)
    m.box((0, ay - 0.009, az + 0.045), (0.44, 0.02, 0.04), "cloth", tint=GREEN_D, ground=1.0, edges=False)
    return m


def build_arm():
    """The arm in its own frame: the drum's axis at the origin, lying level, pointing back (+Y)."""
    m = Mesh(NAME + "_Arm", seed=902)
    r = m.rng
    beam(m, (0, -0.42, 0), (0, 1.52, 0), 0.15, 0.17, "wood", wt(r, 0.95))
    m.box((0, -0.43, 0), (0.19, 0.07, 0.21), "metal", tint=IRON, ground=1.0)                       # the butt, shod in iron
    # lashed to the drum: turns of rope round the drum's middle and round the arm either side of it
    drum(m, (0, 0, 0), 0.215, 0.20, "rope", (0.95, 0.95, 0.95), spin=22.5, grain=False)
    for k in (-1, 0, 1):
        drum(m, (k * 0.062, 0, 0), 0.225, 0.02, "rope", (0.72, 0.70, 0.66), spin=22.5, grain=False)
    for y in (-0.275, 0.275, 0.345):
        m.box((0, y, 0), (0.20, 0.06, 0.22), "rope", tint=(0.92, 0.92, 0.92) if y != 0.345 else (0.74, 0.72, 0.68), ground=1.0, edges=False)
    # an iron band half way, the tie of the windlass's rope, an iron band under the bucket
    plate(m, (0, 0.78, 0), (0.19, 0.08, 0.21), bolts=((0.0, 0.0),), axis=2)
    for y in (ROPE_ON_ARM - 0.045, ROPE_ON_ARM + 0.045):
        m.box((0, y, 0), (0.20, 0.07, 0.22), "rope", tint=(0.95, 0.95, 0.95) if y < ROPE_ON_ARM else (0.76, 0.74, 0.7), ground=1.0, edges=False)
    plate(m, (0, 1.44, 0), (0.19, 0.07, 0.21), bolts=((0.0, 0.0),), axis=2)
    # the bucket: a bowl of boards stepping out towards its rim, iron straps at the corners
    b = np.array([0.0, ARM_REACH, 0.0])
    m.box(b + (0, 0, 0.0), (0.40, 0.40, 0.09), "plank", tint=wt(r, 0.82), grain=True, ground=1.0)
    for (half, z0, z1, tn) in ((0.23, 0.02, 0.16, 0.9), (0.29, 0.13, 0.27, 0.97)):
        zc, zh = (z0 + z1) * 0.5, z1 - z0
        for sy in (-1, 1):
            m.box(b + (0, sy * (half - 0.03), zc), (2 * half, 0.06, zh), "plank", tint=wt(r, tn), grain=True, ground=1.0)
        for sx in (-1, 1):
            m.box(b + (sx * (half - 0.03), 0, zc), (0.06, 2 * half - 0.12, zh), "plank", tint=wt(r, tn - 0.04), grain=True, ground=1.0)
    for sx in (-1, 1):
        for sy in (-1, 1):
            m.box(b + (sx * 0.285, sy * 0.285, 0.20), (0.07, 0.07, 0.17), "metal", tint=IRON, ground=1.0)
            bolt(m, b + (sx * 0.32, sy * 0.285, 0.22), s=0.04, axis=0, out=sx)
    m.box(b + (0, 0, 0.065), (0.34, 0.34, 0.03), "stone_dark", tint=(0.4, 0.38, 0.37), ground=1.0, edges=False)   # the bowl's sooty floor
    return m


SHOT_LAY = ((-0.11, -0.09, 0.16, 0.19), (0.10, -0.10, 0.15, 0.17), (-0.09, 0.11, 0.15, 0.18), (0.11, 0.10, 0.16, 0.19),
            (0.0, 0.0, 0.28, 0.20), (-0.10, 0.02, 0.31, 0.13), (0.09, -0.04, 0.33, 0.12))


def build_stone():
    """The shot heaped in the bucket: blocky stones black with pitch. The arm's origin."""
    m = Mesh(NAME + "_Stone", seed=903)
    r = m.rng
    b = np.array([0.0, ARM_REACH, 0.0])
    for (x, y, z, s) in SHOT_LAY:
        chip(m, b + (x, y, z), (s, s, s * 0.9), r, R=rot_z(r.uniform(0, 90)) @ rot_x(r.uniform(-12, 12)))
    return m


def build_embers(name=NAME + "_Embers", at=None, seed=904):
    """Coals glowing between the stones once the shot is lit."""
    m = Mesh(name, seed=seed)
    r = m.rng
    b = np.array([0.0, ARM_REACH, 0.0]) if at is None else np.asarray(at, np.float64)
    for (x, y, z, s) in ((0.0, -0.10, 0.27, 0.07), (-0.02, 0.10, 0.28, 0.06), (0.11, 0.0, 0.27, 0.06), (-0.12, -0.02, 0.24, 0.05),
                         (0.03, 0.02, 0.40, 0.07), (-0.07, 0.08, 0.385, 0.05), (0.19, 0.13, 0.25, 0.04), (-0.19, -0.14, 0.25, 0.04)):
        m.box(b + (x, y, z), (s, s, s), "ember", R=rot_z(r.uniform(0, 90)), ground=1.0, edges=False, moss=float(r.random()))
    return m


def build_ball(name, seed, coals=True, size=1.0):
    """A ball of pitch-black stones about its own middle: the shot in the hands, and (with coals) in flight."""
    m = Mesh(name, seed=seed)
    r = m.rng
    for (x, y, z, s) in ((-0.09, -0.07, -0.05, 0.19), (0.09, -0.08, -0.04, 0.18), (-0.08, 0.09, -0.06, 0.18), (0.09, 0.08, -0.05, 0.19),
                         (0.0, 0.0, 0.09, 0.21), (-0.10, 0.01, 0.10, 0.13), (0.10, -0.02, 0.11, 0.13), (0.0, -0.01, -0.15, 0.15)):
        chip(m, np.array([x, y, z]) * size, np.array([s, s, s * 0.92]) * size, r, R=rot_z(r.uniform(0, 90)) @ rot_x(r.uniform(-20, 20)))
    if coals:
        for (x, y, z, s) in ((0.0, -0.11, 0.02, 0.07), (0.0, 0.12, 0.0, 0.07), (0.12, 0.0, 0.03, 0.06), (-0.12, 0.0, 0.02, 0.06), (0.02, 0.01, 0.2, 0.07),
                             (0.0, 0.0, -0.2, 0.06), (-0.14, -0.1, 0.1, 0.045), (0.14, 0.11, 0.1, 0.045)):
            m.box(np.array([x, y, z]) * size, (s * size, s * size, s * size), "ember", R=rot_z(r.uniform(0, 90)), ground=1.0, edges=False, moss=float(r.random()))
    return m


def build_rope():
    m = Mesh(NAME + "_Rope", seed=905)
    for k in range(8):
        m.box((0, 0, (k + 0.5) / 8.0), (0.045, 0.045, 1.0 / 8.0), "rope", tint=(0.96, 0.96, 0.96) if k % 2 else (0.74, 0.72, 0.68), ground=1.0, edges=False)
    return m


def build_crank():
    """The crank, its throw standing UP from the windlass's axis (the origin); the grip stands out to the right (-X)."""
    m = Mesh(NAME + "_Crank", seed=906)
    r = m.rng
    m.box((-0.045, 0, 0), (0.05, 0.11, 0.11), "metal", tint=IRON, ground=1.0)
    m.box((-0.045, 0, CRANK_R * 0.5), (0.045, 0.065, CRANK_R + 0.07), "metal", tint=IRON, ground=1.0)
    bolt(m, (-0.07, 0, 0), s=0.05, axis=0, out=-1)
    m.box((-0.045 - 0.025 - 0.13, 0, CRANK_R), (0.26, 0.06, 0.06), "wood", tint=wt(r, 0.84), grain=True, ground=1.0)
    m.box((-0.045 - 0.025 - 0.265, 0, CRANK_R), (0.012, 0.075, 0.075), "metal", tint=IRON, ground=1.0)
    return m


CRANK_GRIP = np.array([-0.045 - 0.025 - 0.13, 0.0, CRANK_R])          # the middle of the grip, from the crank's origin


def build_lever():
    """The release lever standing up from its foot (the origin): an iron-shod bar with a rope-bound grip."""
    m = Mesh(NAME + "_Lever", seed=907)
    r = m.rng
    m.box((0, 0, 0.06), (0.07, 0.085, 0.12), "metal", tint=IRON, ground=1.0)
    m.box((0, 0, LEVER_LEN * 0.5 + 0.05), (0.06, 0.06, LEVER_LEN - 0.10), "wood_dark", tint=wt(r, 0.78), grain=True, ground=1.0)
    m.box((0, 0, LEVER_LEN - 0.07), (0.068, 0.075, 0.14), "rope", tint=(0.9, 0.9, 0.9), ground=1.0, edges=False)
    m.box((0, 0, LEVER_LEN + 0.01), (0.07, 0.085, 0.03), "metal", tint=IRON, ground=1.0)
    return m


LEVER_GRIP = np.array([0.0, 0.0, LEVER_LEN - 0.07])


def build_pennant():
    """The pennant: a swallow-tailed strip of the side's colour trailing back from its pole (the origin: the pole, at
    the pennant's middle height)."""
    m = Mesh(NAME + "_Pennant", seed=908)
    m.box((0, 0.21, 0), (0.026, 0.36, 0.26), "cloth", tint=GREEN, ground=1.0, edges=False)
    m.box((0, 0.03, 0), (0.034, 0.06, 0.28), "cloth", tint=GREEN_D, ground=1.0, edges=False)
    for sz in (-1, 1):
        m.box((0, 0.46, sz * 0.085), (0.026, 0.14, 0.09), "cloth", tint=GREEN, ground=1.0, edges=False)
        m.box((0, 0.56, sz * 0.105), (0.026, 0.07, 0.05), "cloth", tint=GREEN_D, ground=1.0, edges=False)
        m.box((0, 0.24, sz * 0.118), (0.03, 0.30, 0.025), "cloth", tint=GREEN_D, ground=1.0, edges=False)
    return m


def build_wheel(side, name):
    """A solid wheel of six crossed slabs (twelve sides) in an iron tyre, its hub standing out on the outer side."""
    m = Mesh(name, seed=910 + (1 if side > 0 else 0))
    r = m.rng
    # six slabs turned 30 degrees apart: twelve sides. Each a hair thinner than the last, so no two faces share a plane
    for k in range(6):
        rr = WHEEL_R
        m.box((0, 0, 0), (WHEEL_T * 0.55 - 0.004 * k, 2 * rr * math.cos(math.radians(15)), 2 * rr * math.sin(math.radians(15)) * 1.02), "metal", R=rot_x(30 * k + 15),
              tint=IRON, ground=1.0)
        rr = WHEEL_R - 0.035
        m.box((0, 0, 0), (WHEEL_T - 0.004 * k, 2 * rr * math.cos(math.radians(15)), 2 * rr * math.sin(math.radians(15)) * 1.02), "wood", R=rot_x(30 * k + 15),
              tint=wt(r, 0.84 - 0.02 * k), grain=True, ground=1.0)
    m.box((side * (WHEEL_T * 0.5 + 0.02), 0, 0), (0.05, 0.56, 0.11), "wood_dark", tint=wt(r, 0.7), grain=True, ground=1.0)       # a batten across the boards
    m.box((side * (WHEEL_T * 0.5 + 0.02), 0, 0), (0.05, 0.11, 0.56), "wood_dark", tint=wt(r, 0.66), grain=True, ground=1.0)
    m.box((side * (WHEEL_T * 0.5 + 0.045), 0, 0), (0.07, 0.17, 0.17), "metal", tint=IRON, ground=1.0)
    bolt(m, (side * (WHEEL_T * 0.5 + 0.08), 0, 0), s=0.07, axis=0, out=side)
    for (y, z) in ((0.2, 0), (-0.2, 0), (0, 0.2), (0, -0.2)):
        bolt(m, (side * (WHEEL_T * 0.5 + 0.045), y, z), s=0.045, axis=0, out=side)
    return m


def parts():
    """name -> (mesh or None, pivot (art metres), parent)."""
    out = {}
    out["Chassis"] = (build_chassis(), np.zeros(3), "")
    out["Arm"] = (build_arm(), PIVOT, "Chassis")
    out["Stone"] = (build_stone(), PIVOT, "Arm")
    out["Embers"] = (build_embers(), PIVOT, "Arm")
    out["Bucket"] = (None, PIVOT + (0, ARM_REACH, 0.20), "Arm")
    out["RopeTie"] = (None, PIVOT + (0, ROPE_ON_ARM, -0.10), "Arm")
    out["Rope"] = (build_rope(), WINCH + (0, 0, WINCH_R - 0.02), "Chassis")
    crank_at = WINCH + (CRANK_X, 0, 0)
    out["Crank"] = (build_crank(), crank_at, "Chassis")
    out["CrankGrip"] = (None, crank_at + CRANK_GRIP, "Crank")
    out["Lever"] = (build_lever(), LEVER + (0, 0, 0.06), "Chassis")
    out["LeverGrip"] = (None, LEVER + (0, 0, 0.06) + LEVER_GRIP, "Lever")
    out["Pennant"] = (build_pennant(), POLE + (0, 0.025, 0.60), "Chassis")
    for key, sx, sy in (("WheelFL", 1, -1), ("WheelFR", -1, -1), ("WheelRL", 1, 1), ("WheelRR", -1, 1)):
        out[key] = (build_wheel(sx, NAME + "_" + key), np.array([sx * WHEEL_X, sy * WHEEL_Y, WHEEL_R]), "Chassis")
    out["PushL"] = (None, TRANSOM + (0.22, 0, 0.045), "Chassis")
    out["PushR"] = (None, TRANSOM + (-0.22, 0, 0.045), "Chassis")
    out["Crate"] = (None, CRATE + (0, 0, 0.10), "Chassis")
    out["StandCrank"] = (None, STAND_CRANK, "")
    out["StandRear"] = (None, STAND_REAR, "")
    out["Shot"] = (build_ball(NAME + "_Shot", 920, coals=False, size=0.8), CRATE + (0, 0, 0.3), "")
    return out


def posed(ps, arm=EASE, crank=0.0, lever=-10.0, skip=("Shot",)):
    """The whole machine as one mesh, posed as the engine poses it (for the pictures)."""
    whole = Mesh("posed")
    a = math.radians(arm)
    for key, (mesh, pivot, parent) in ps.items():
        if mesh is None or key in skip:
            continue
        R, pos = np.eye(3), np.asarray(pivot, np.float64)
        if key in ("Arm", "Stone", "Embers"):
            R = rot_x(arm)
            pos = PIVOT
        elif key == "Rope":
            tie = PIVOT + rot_x(arm) @ np.array([0, ROPE_ON_ARM, -0.10])
            d = tie - pos
            L = float(np.linalg.norm(d))
            z = d / L
            x = np.array([1.0, 0, 0])
            y = np.cross(z, x)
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
    meta = {}
    quads = 0
    for key, (mesh, pivot, parent) in ps.items():
        entry = dict(mesh="", pivot=[round(float(v), 5) for v in pivot], parent=parent)
        if mesh is not None:
            mesh.export(OUT, extra=dict(part=key, pivot=entry["pivot"]))
            entry["mesh"] = mesh.name
            quads += mesh.count()
            print("  %-10s %5d quads  %s" % (key, mesh.count(), ",".join(sorted(s for s in mesh.q if mesh.q[s]))))
        meta[key] = entry
    ball = build_ball(NAME + "_Fireball", 921, coals=True)
    ball.export(OUT)
    rig = dict(height=HEIGHT, radius=RADIUS, mesh_yaw=-90.0, stride=round(2.0 * math.pi * WHEEL_R, 4), kind="machine",
               parts=dict([("Body", dict(mesh="", pivot=[0.0, 0.0, 0.6], parent="")),
                           ("Chest", dict(mesh="", pivot=[0.0, 0.0, 1.2], parent="Body"))] + list(meta.items())),
               arm=dict(ease=EASE, cocked=COCKED, loosed=LOOSED, reach=ARM_REACH), rope=dict(length=1.0, on_arm=ROPE_ON_ARM),
               wheel_radius=WHEEL_R, crank_radius=CRANK_R, shot=ball.name)
    with open(os.path.join(OUT, NAME + ".json"), "w") as f:
        json.dump(rig, f, indent=1)
    print("%s: %d parts, %d quads; the rig: %s" % (NAME, len(meta), quads, os.path.join(OUT, NAME + ".json")))
    return ps


def preview(ps):
    import rdpreview as P
    P.TEXDIR = TEXDIR
    P.SLOT_TEX["cloth"] = "paint"
    P.SLOT_TEX["ember"] = "glow"
    folder = os.path.join(OUT, "Previews")
    os.makedirs(folder, exist_ok=True)
    ground = Mesh("g")
    g = 4.0
    ground.quad("ground_side", [[-g, -g, 0], [g, -g, 0], [g, g, 0], [-g, g, 0]], np.array([[0, 0], [2 * g, 0], [2 * g, 2 * g], [0, 2 * g]]) * K.UVS)
    for tag, arm, crank, pos in (("ease", EASE, 0.0, (-4.6, 5.2, 3.6)), ("cocked", COCKED, 120.0, (-4.6, 5.2, 3.6)), ("front", EASE, 0.0, (4.4, -5.4, 3.0)),
                                 ("loosed", LOOSED, 240.0, (-6.6, 0.4, 2.2)), ("side", COCKED, 0.0, (-6.8, 0.6, 1.4))):
        whole = posed(ps, arm=arm, crank=crank, skip=("Shot",) + (("Stone", "Embers") if tag == "loosed" else ()))
        cam = P.camera(pos, (0, 0.2, 1.15), 30.0, (1100, 800))
        P.render([ground, whole], cam, os.path.join(folder, "catapult_%s.png" % tag))
        print("preview:", os.path.join(folder, "catapult_%s.png" % tag))


if __name__ == "__main__":
    PS = export_all()
    if "--preview" in ARGS:
        preview(PS)
