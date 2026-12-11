#!/usr/bin/env python3
"""Highcliff Reach's own props, built with the redesign's kit (rdkit, rdassets' helpers): SourceArt/Redesign/Meshes/SM_RD_*.glb.

    Tools/.venv/Scripts/python.exe Tools/redesign/hcassets.py [name ...] [--preview]

Every prop is made of cut and chipped stone in courses, weathered timber and clay tile, with its own small things:
  SM_RD_ArchBridge     a stone bridge of three segmental arches on two piers with cutwaters and refuges, voussoirs,
                       spandrels in courses, parapets with coping, a deck of set stone (16 m; the deck's top is z 0)
  SM_RD_FootBridge     one wide arch in front of the falls (15 m, narrower, low parapets)
  SM_RD_Cottage        a stone cottage: quoins, a plank door under a lintel, lit windows with shutters, a terracotta
                       roof with moss, a chimney stack with pots (the smoke's place), a woodpile under a lean-to, a
                       bench, barrels, a water butt, a leaning cart wheel, a lantern by the door
  SM_RD_KeepRuin       the old keep on Keep Rock: broken walls in courses, a gateway arch, a corner tower's stump with
                       slits, a fallen wall in a spill of rubble, ivy
  SM_RD_WatchtowerRuin the ruined watchtower on the far ridge
  SM_RD_Sheepfold      a dry-stone fold with a gap, a lean-to and hay
  SM_RD_Signpost, SM_RD_Rails, SM_RD_Spoil_A/B, SM_RD_Pine_A..C_Trunk/_Leaves, SM_RD_Boulder_A..C, SM_RD_Rowboat,
  SM_RD_Woodpile
Front on -Y, origin the footprint's middle on the ground (bridges: the deck's middle on its top), as rdassets.
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K  # noqa: E402
import rdassets as A  # noqa: E402
from rdkit import Mesh, T, rot_x, rot_y, rot_z  # noqa: E402
from rdassets import chipped, beam, wheel, lantern, chain, ore_heap, roof_slope, leaf_cluster, stone_tint, wood_tint  # noqa: E402


def course_wall(m, p0, p1, z0, height, thick, rng, top=None, moss=0.12, holes=0.0, quoin=False, slot="stone", base_moss=0.4, tint=0.9,
                lengths=(0.5, 0.62, 0.75, 0.9, 1.1), courses=(0.32, 0.38, 0.45), skip=None, face="all"):
    """A wall of cut stone in courses from p0 to p1 (x, y), its foot at z0: blocks of uneven length, each course
    offset from the last. top(t, t_len) -> the wall's height at that place (a broken wall's ragged top); holes: the
    share of blocks missing near the top; quoin: bigger blocks at both ends. skip(t, z) -> True leaves a block out
    (a door, a window)."""
    p0, p1 = np.asarray(p0, np.float64), np.asarray(p1, np.float64)
    L = float(np.linalg.norm(p1 - p0))
    d = (p1 - p0) / L
    yaw = math.degrees(math.atan2(d[1], d[0]))
    R = rot_z(yaw)
    z = 0.0
    k = 0
    n = 0
    while z < height - 0.05:
        ch = min(float(rng.choice(courses)), height - z)
        if height - z - ch < 0.18:
            ch = height - z
        t = -float(rng.uniform(0.0, 0.45)) if k % 2 else 0.0
        while t < L - 0.02:
            bl = float(rng.choice(lengths))
            if quoin and (t < 0.05 or t + bl > L - 0.05):
                bl = max(bl, 0.95)
            a0, a1 = max(t, 0.0), min(t + bl, L)
            t += bl
            if a1 - a0 < 0.12:
                continue
            mid = (a0 + a1) * 0.5
            hmax = height if top is None else top(mid, L)
            if z + ch * 0.5 > hmax:
                continue
            if skip is not None and skip(mid, z + ch * 0.5):
                continue
            if holes > 0 and top is not None and z + ch > hmax - 0.9 and rng.random() < holes:
                continue
            c2 = p0 + d * mid
            th = thick + (rng.uniform(-0.04, 0.05) if face == "all" else 0.0)
            near_foot = max(0.0, 1.0 - z / 1.0)
            mo = float(np.clip(moss * rng.uniform(0.0, 1.6) + base_moss * near_foot * rng.random() + ((0.35 if top is not None else 0.12) if z + ch > hmax - 0.5 else 0.0), 0, 1))
            chipped(m, (c2[0], c2[1], z0 + z + ch * 0.5), (a1 - a0 - 0.014, th, ch - 0.012), slot, R=R, tint=stone_tint(rng, tint, 0.08, 0.04),
                    moss=mo, chips=int(rng.choice([0, 1, 1, 2])), rng=rng, cell=0.0625 if min(a1 - a0, ch) < 0.42 else 0.125, ground=0.9 if z < 0.3 else 1.0)
            n += 1
        z += ch
        k += 1
    return n


def vines_on(m, p0, p1, z, side, rng, every=1.4, share=0.45):
    """Ivy over a wall's top on one side (side: +1 / -1 along the wall's left normal)."""
    p0, p1 = np.asarray(p0, np.float64), np.asarray(p1, np.float64)
    L = float(np.linalg.norm(p1 - p0))
    d = (p1 - p0) / L
    nrm = np.array([-d[1], d[0]]) * side
    yaw = math.degrees(math.atan2(-nrm[0], nrm[1]))           # the card hangs on its -Y side: turned so -Y is the outward normal
    t = rng.uniform(0.2, every)
    while t < L - 0.3:
        if rng.random() < share:
            v = A.get("SM_RD_Vine_%s" % "AB"[int(rng.integers(0, 2))])
            p = p0 + d * t + nrm * 0.05
            m.add(v, (p[0], p[1], z(t) + 0.04 if callable(z) else z + 0.04), yaw, float(rng.uniform(0.8, 1.4)), tint=(0.9, 1.0, 0.9))
        t += rng.uniform(0.6, every)


# ------------------------------------------------------------------------------------------------ the bridges
def build_bridge(name="SM_RD_ArchBridge", L=16.0, W=4.4, arches=((-7.55, -4.45, 0.75), (-3.35, 3.35, 1.2), (4.45, 7.55, 0.75)), spring=-2.0, water=-2.25,
                 parapet=0.86, seed=700, refuges=True):
    """A stone arch bridge along X, the deck's top at z 0 and its middle at the origin. arches: (x0, x1, rise)."""
    m = Mesh(name, seed=seed)
    r = m.rng
    hw = W * 0.5
    pt = 0.42                                               # the parapets' thickness
    deck_b = -0.42                                          # the deck's underside
    bed = water - 1.8

    def extrados(x):
        """The arches' backs: the highest point of masonry below the spandrel at x."""
        best = spring
        for (x0, x1, rise) in arches:
            s = (x1 - x0) * 0.5
            if x0 <= x <= x1:
                Rr = (s * s + rise * rise) / (2.0 * rise)
                zc = spring + rise - Rr
                u = x - (x0 + x1) * 0.5
                best = max(best, zc + math.sqrt(max(Rr * Rr - u * u, 0.0)) + 0.5)
        return best

    # the arches: voussoirs round each intrados, the soffit under them
    for (x0, x1, rise) in arches:
        s = (x1 - x0) * 0.5
        cx = (x0 + x1) * 0.5
        Rr = (s * s + rise * rise) / (2.0 * rise)
        zc = spring + rise - Rr
        half = math.asin(min(1.0, s / Rr))
        nv = max(7, int(round(2 * half * (Rr + 0.25) / 0.42)))
        for i in range(nv):
            a0 = -half + 2 * half * i / nv
            a1 = -half + 2 * half * (i + 1) / nv
            am = (a0 + a1) * 0.5
            arc = (a1 - a0) * (Rr + 0.27)
            depth = 0.55 if i % 2 else 0.48                 # (alternating long and short voussoirs: the arch ring's ragged back)
            c = (cx + math.sin(am) * (Rr + depth * 0.5), 0.0, zc + math.cos(am) * (Rr + depth * 0.5))
            chipped(m, c, (arc - 0.02, W - 0.02, depth), "stone", R=rot_y(math.degrees(am)), tint=stone_tint(r, 0.93, 0.06),
                    moss=float(np.clip(0.25 + r.uniform(-0.2, 0.3), 0, 1)), chips=int(r.choice([0, 1, 1])), rng=r, cell=0.125, ground=1.0)
        # (the arch's inner face: a dark barrel so the underside reads)
        n2 = 10
        for i in range(n2):
            a0 = -half + 2 * half * i / n2
            a1 = -half + 2 * half * (i + 1) / n2
            am = (a0 + a1) * 0.5
            m.box((cx + math.sin(am) * (Rr + 0.05), 0.0, zc + math.cos(am) * (Rr + 0.05)), ((a1 - a0) * Rr + 0.03, W - 0.1, 0.1), "stone_dark",
                  R=rot_y(math.degrees(am)), tint=(0.62, 0.62, 0.6), ground=1.0, edges=False)
    # piers between the arches, with cutwaters both ways and a refuge over each
    piers = []
    for (a, b) in zip(arches[:-1], arches[1:]):
        piers.append((a[1], b[0]))
    for (px0, px1) in piers:
        pc, pw = (px0 + px1) * 0.5, px1 - px0
        course_wall(m, (px0, -hw), (px0, hw), bed, spring - bed, 0.36, r, moss=0.7, base_moss=1.0, lengths=(0.55, 0.7, 0.85))
        course_wall(m, (px1, hw), (px1, -hw), bed, spring - bed, 0.36, r, moss=0.7, base_moss=1.0, lengths=(0.55, 0.7, 0.85))
        m.box((pc, 0, (bed + spring) * 0.5), (pw - 0.5, W - 0.2, spring - bed), "stone_dark", tint=(0.6, 0.6, 0.6), ground=1.0, edges=False)
        for sy in (-1, 1):                                  # the cutwaters: turned blocks, a point upstream and down
            z = bed
            while z < spring + 0.9:
                ch = float(r.choice([0.38, 0.45]))
                k = math.sqrt(2.0) * 0.5 * pw
                chipped(m, (pc, sy * (hw + k * 0.25), z + ch * 0.5), (k, k, ch - 0.01), "stone", R=rot_z(45.0 + r.uniform(-2, 2)), tint=stone_tint(r, 0.9, 0.08),
                        moss=float(np.clip(0.6 + r.uniform(-0.3, 0.3) - (z - water) * 0.2, 0, 1)), chips=1, rng=r, cell=0.125, ground=1.0)
                z += ch
            if refuges:                                     # a refuge: the parapet steps out over the cutwater
                m.box((pc, sy * (hw + 0.35), spring + 0.9 + (deck_b - spring - 0.9) * 0.5 - 0.05), (pw * 0.8, 0.8, deck_b - spring - 0.8), "stone", tint=stone_tint(r, 0.9),
                      moss=0.3, ground=1.0)
                m.box((pc, sy * (hw + 0.35), -0.06), (pw * 0.9, 0.82, 0.12), "cobble", tint=stone_tint(r, 0.9), ground=1.0)
                course_wall(m, (pc - pw * 0.5, sy * (hw + 0.55)), (pc + pw * 0.5, sy * (hw + 0.55)), 0.0, parapet, pt, r, moss=0.3, base_moss=0.2,
                            lengths=(0.45, 0.6))
                m.box((pc, sy * (hw + 0.55), parapet + 0.06), (pw + 0.1, pt + 0.1, 0.12), "stone", tint=stone_tint(r, 0.97, 0.03), moss=0.3, ground=1.0)
    # the abutments: masonry into the banks, a little wider than the deck
    for sx in (-1, 1):
        x_in, x_out = sx * arches[-1 if sx > 0 else 0][1 if sx > 0 else 0], sx * (L * 0.5)
        x_in = arches[-1][1] if sx > 0 else arches[0][0]
        a, b = (x_in, x_out) if sx > 0 else (x_out, x_in)
        for sy in (-1, 1):
            course_wall(m, (a, sy * (hw + 0.1)), (b, sy * (hw + 0.1)), bed + 0.6, -bed - 0.6 + deck_b, 0.5, r, moss=0.45, base_moss=1.0, quoin=True)
        m.box(((a + b) * 0.5, 0, (bed + deck_b) * 0.5), (b - a, W, deck_b - bed), "stone_dark", tint=(0.6, 0.6, 0.6), ground=1.0, edges=False)
    # the spandrels: courses on both faces, from the arches' backs to the deck
    for sy in (-1, 1):
        y = sy * (hw - 0.17)
        z = spring
        k = 0
        while z < deck_b - 0.05:
            ch = min(float(r.choice([0.34, 0.4, 0.46])), deck_b - z)
            x = -L * 0.5 + 0.9 - (r.uniform(0, 0.4) if k % 2 else 0.0)
            while x < L * 0.5 - 0.9:
                bl = float(r.choice([0.5, 0.62, 0.75, 0.9]))
                a0, a1 = max(x, -L * 0.5 + 0.9), min(x + bl, L * 0.5 - 0.9)
                x += bl
                if a1 - a0 < 0.15:
                    continue
                if z + ch * 0.5 < max(extrados(a0), extrados(a1)) - 0.12:
                    continue
                chipped(m, ((a0 + a1) * 0.5, y, z + ch * 0.5), (a1 - a0 - 0.014, 0.36, ch - 0.012), "stone", tint=stone_tint(r, 0.9, 0.08), moss=float(r.uniform(0.0, 0.45)),
                        chips=int(r.choice([0, 1, 1, 2])), rng=r, cell=0.0625 if ch < 0.4 else 0.125, ground=1.0)
            z += ch
            k += 1
    for (x0, x1, rise) in arches:                          # the fill over each arch (hidden behind the faces)
        m.box(((x0 + x1) * 0.5, 0, (spring + rise + deck_b) * 0.5 + 0.05), (x1 - x0, W - 0.7, deck_b - spring - rise + 0.2), "stone_dark", tint=(0.55, 0.55, 0.55),
              ground=1.0, edges=False)
    # a string course under the parapets, the deck of set stone, the parapets with their coping
    for sy in (-1, 1):
        x = -L * 0.5
        while x < L * 0.5 - 0.05:
            bl = min(float(r.choice([0.75, 0.9, 1.1])), L * 0.5 - x)
            chipped(m, (x + bl * 0.5, sy * (hw + 0.04), deck_b + 0.13), (bl - 0.014, 0.5, 0.26), "stone", tint=stone_tint(r, 0.97, 0.04), moss=0.2, chips=1, rng=r,
                    cell=0.0625, ground=1.0)
            x += bl
    m.box((0, 0, (deck_b - 0.0) * 0.5 - 0.04), (L, W - 2 * pt, -deck_b - 0.08), "stone_dark", tint=(0.6, 0.6, 0.6), ground=1.0, edges=False)
    x = -L * 0.5 - 0.6
    while x < L * 0.5 + 0.6 - 0.05:                        # set stones: rows across, each stone its own length and tint, flush within a centimetre
        bl = min(float(r.choice([0.42, 0.5, 0.62])), L * 0.5 + 0.6 - x)
        y = -(hw - pt)
        while y < hw - pt - 0.05:
            bw = min(float(r.choice([0.5, 0.62, 0.75, 0.9])), hw - pt - y)
            m.box((x + bl * 0.5, y + bw * 0.5, -0.06 + r.uniform(-0.008, 0.008)), (bl - 0.03, bw - 0.03, 0.12), "cobble", tint=stone_tint(r, 0.88, 0.1, 0.05),
                  moss=float(np.clip(r.uniform(-0.6, 0.5), 0, 1)), ground=1.0)
            y += bw
        x += bl
    for sy in (-1, 1):
        course_wall(m, (-L * 0.5, sy * (hw - pt * 0.5)), (L * 0.5, sy * (hw - pt * 0.5)), 0.0, parapet - 0.1, pt, r, moss=0.12, base_moss=0.1,
                    lengths=(0.5, 0.62, 0.75, 0.9), courses=(0.36, 0.4, 0.44))
        x = -L * 0.5
        while x < L * 0.5 - 0.05:                          # coping: wider stones, a little gap between, some lifted
            bl = min(float(r.choice([0.7, 0.85, 1.0])), L * 0.5 - x)
            m.box((x + bl * 0.5, sy * (hw - pt * 0.5), parapet - 0.04), (bl - 0.03, pt + 0.1, 0.13), "stone",
                  tint=stone_tint(r, 0.98, 0.04), moss=float(np.clip(r.uniform(-0.5, 0.5), 0, 1)), ground=1.0)
            x += bl
        for xe in (-L * 0.5, L * 0.5):                     # the end posts
            chipped(m, (xe, sy * (hw - pt * 0.5), (parapet + 0.35) * 0.5), (0.62, pt + 0.18, parapet + 0.35), "stone", tint=stone_tint(r, 0.95), moss=0.4, chips=2, rng=r,
                    cell=0.125, ground=0.85)
        vines_on(m, (-L * 0.5 + 1.0, sy * hw), (L * 0.5 - 1.0, sy * hw), parapet - 0.1, -sy, r, every=2.2, share=0.3)
    m.block((0, -(hw - pt * 0.5), parapet * 0.5), (L, pt, parapet))
    m.block((0, hw - pt * 0.5, parapet * 0.5), (L, pt, parapet))
    return m


def build_footbridge():
    return build_bridge("SM_RD_FootBridge", L=15.0, W=3.4, arches=((-5.6, 5.6, 1.25),), spring=-1.35, water=-1.5, parapet=0.72, seed=720, refuges=False)


# ------------------------------------------------------------------------------------------------ the cottage
def build_cottage():
    m = Mesh("SM_RD_Cottage", seed=740)
    r = m.rng
    W, D = 7.0, 5.0
    hx, hy = W * 0.5, D * 0.5
    wall_h = 3.0
    door = (-1.2, 1.1, 2.1)                                # (x, width, height) on the front
    wins = [(1.5, 1.2, 0.85), (-hx + 0.0, 0.0, 0.0)]
    front_skip = lambda t, z: (abs(t - (door[0] + hx)) < door[1] * 0.5 + 0.04 and z < door[2]) or (abs(t - (1.6 + hx)) < 0.45 and 1.05 < z < 1.95)
    back_skip = lambda t, z: abs(t - (hx + 0.6)) < 0.45 and 1.05 < z < 1.95
    side_skip = lambda t, z: abs(t - (hy - 0.25)) < 0.38 and 1.15 < z < 1.85
    course_wall(m, (-hx, -hy), (hx, -hy), 0.0, wall_h, 0.5, r, quoin=True, skip=front_skip, moss=0.2, base_moss=0.6)
    course_wall(m, (hx, hy), (-hx, hy), 0.0, wall_h, 0.5, r, quoin=True, skip=back_skip, moss=0.2, base_moss=0.6)
    course_wall(m, (-hx, hy - 0.25), (-hx, -hy + 0.25), 0.0, wall_h, 0.5, r, skip=side_skip, moss=0.25, base_moss=0.6)
    course_wall(m, (hx, -hy + 0.25), (hx, hy - 0.25), 0.0, wall_h, 0.5, r, moss=0.25, base_moss=0.6)
    m.box((0, 0, wall_h * 0.5), (W - 0.9, D - 0.9, wall_h), "stone_dark", tint=(0.3, 0.28, 0.26), ground=1.0, edges=False)          # (the dark inside)
    # the gables: courses stepping in towards the ridge
    ridge_z = wall_h + 2.25
    for sx in (-1, 1):
        z = wall_h
        while z < ridge_z - 0.25:
            half = hy * (1.0 - (z - wall_h + 0.2) / (ridge_z - wall_h))
            if half < 0.2:
                break
            ch = 0.36
            course_wall(m, (sx * hx, -half), (sx * hx, half), z, ch, 0.48, r, moss=0.15, base_moss=0.0, lengths=(0.45, 0.6, 0.75))
            z += ch
    # the door: planks under a heavy lintel, iron straps; a step of one stone
    dx = door[0]
    m.box((dx, -hy - 0.02, wall_h * 0.0 + door[2] + 0.14), (door[1] + 0.7, 0.56, 0.28), "wood_dark", tint=wood_tint(r, 0.78), grain=True, ground=1.0)
    for i in range(4):
        m.box((dx - door[1] * 0.5 + (i + 0.5) * door[1] / 4, -hy + 0.12, door[2] * 0.5), (door[1] / 4 - 0.015, 0.07, door[2]), "plank", tint=wood_tint(r, 0.72, 0.1),
              grain=True, ground=1.0)
    for z in (0.45, 1.6):
        m.box((dx, -hy + 0.07, z), (door[1] - 0.1, 0.03, 0.07), "metal", tint=(0.55, 0.55, 0.55), ground=1.0)
    m.box((dx + door[1] * 0.3, -hy + 0.05, 1.05), (0.07, 0.05, 0.07), "metal", tint=(0.7, 0.68, 0.6), ground=1.0)
    chipped(m, (dx, -hy - 0.45, 0.08), (door[1] + 0.4, 0.6, 0.16), "stone", tint=stone_tint(r, 0.92), moss=0.2, chips=1, rng=r, cell=0.0625, ground=0.85)
    # the windows: lit panes in a frame of timber, a lintel, a sill, shutters standing open
    for (wx, wy, nrm, wide) in ((1.6, -hy, -1, True), (-0.6, hy, 1, True)):
        m.box((wx, wy - nrm * 0.12, 1.5), (0.82, 0.08, 0.82), "glow", ground=1.0, edges=False, moss=float(r.random()))
        m.box((wx, wy + nrm * 0.02, 1.5), (0.06, 0.1, 0.86), "wood_dark", tint=wood_tint(r, 0.7), ground=1.0)
        m.box((wx, wy + nrm * 0.02, 1.5), (0.86, 0.1, 0.06), "wood_dark", tint=wood_tint(r, 0.7), ground=1.0)
        m.box((wx, wy + nrm * 0.06, 2.07), (1.3, 0.56, 0.22), "wood_dark", tint=wood_tint(r, 0.78), grain=True, ground=1.0)
        chipped(m, (wx, wy + nrm * 0.18, 1.0), (1.2, 0.36, 0.12), "stone", tint=stone_tint(r, 0.97), moss=0.3, chips=1, rng=r, cell=0.0625, ground=1.0)
        for sx in (-1, 1):
            Rr = rot_z(sx * nrm * 70.0)
            m.box((wx + sx * 0.82, wy + nrm * 0.2, 1.5), (0.42, 0.05, 0.86), "plank", R=Rr, tint=wood_tint(r, 0.62, 0.08), grain=True, ground=1.0)
        if nrm < 0:                                          # a flower box under the front window
            m.box((wx, wy - 0.22, 0.88), (1.0, 0.26, 0.2), "plank", tint=wood_tint(r, 0.7), grain=True, ground=1.0)
            for k in range(3):
                m.add(A.get(["SM_RD_Poppy_A", "SM_RD_WhiteFlower_A", "SM_RD_Poppy_B"][k]), (wx - 0.32 + 0.32 * k, wy - 0.22, 0.98), r.uniform(0, 360), 0.55)
    m.box((-hx, 0.0, 1.5), (0.08, 0.6, 0.62), "glow", ground=1.0, edges=False, moss=float(r.random()))           # a small window in the west gable
    m.lights.append([0.4, 0.0, 1.7, 0.7])
    # the roof: courses of clay tile on rafters, the ridge along X, overhanging the gables, barge boards
    eave_y, eave_z = hy + 0.6, wall_h + 0.05
    for sy in (-1, 1):
        roof_slope(m, r, -hx - 0.55, hx + 0.55, sy * eave_y, 0.0, eave_z, ridge_z + 0.12, moss=0.4)
    for sy in (-1, 1):                                     # the wall plates the rafters sit on (notched over them)
        m.box((0.0, sy * hy, wall_h + 0.08), (W + 0.3, 0.32, 0.16), "wood_dark", tint=wood_tint(r, 0.7), grain=True, ground=1.0)
    for x in np.linspace(-hx - 0.45, hx + 0.45, 6):
        for sy in (-1, 1):
            beam(m, (x, sy * (eave_y - 0.05), eave_z - 0.1), (x, 0.0, ridge_z - 0.08), 0.14, 0.2, "wood_dark", wood_tint(r, 0.68))
    for sx in (-1, 1):
        for sy in (-1, 1):
            beam(m, (sx * (hx + 0.58), sy * (eave_y + 0.05), eave_z - 0.02), (sx * (hx + 0.58), 0.0, ridge_z + 0.2), 0.09, 0.3, "wood", wood_tint(r, 0.78))
    for x in np.arange(-hx - 0.5, hx + 0.55, 0.5):
        m.box((x + 0.25, 0, ridge_z + 0.3), (0.47, 0.44, 0.14), "tile", tint=np.ones(3) * r.uniform(0.78, 0.95), moss=r.uniform(0.2, 1.0), ground=1.0)
    # the chimney: a stack against the east gable, rising through the eave line; a cap and two pots
    cx0 = hx + 0.42
    z = 0.0
    k = 0
    while z < ridge_z + 1.25:
        ch = float(r.choice([0.34, 0.4]))
        for (ox, oy, sx_, sy_) in (((0.0, -0.25, 0.86, 0.48), (0.0, 0.25, 0.86, 0.48)) if k % 2 else ((-0.2, 0.0, 0.46, 0.98), (0.23, 0.0, 0.4, 0.98))):
            chipped(m, (cx0 + ox, oy, z + ch * 0.5), (sx_ - 0.012, sy_ - 0.012, ch - 0.012), "stone", tint=stone_tint(r, 0.86 + 0.06 * (z / ridge_z), 0.06), moss=r.uniform(0.0, 0.4),
                    chips=1, rng=r, cell=0.0625, ground=0.9 if z < 0.4 else 1.0)
        z += ch
        k += 1
    top = z
    m.box((cx0, 0, top + 0.06), (1.06, 1.16, 0.12), "stone", tint=stone_tint(r, 0.95), moss=0.4, ground=1.0)
    for oy in (-0.22, 0.24):
        m.box((cx0 + r.uniform(-0.05, 0.05), oy, top + 0.3), (0.28, 0.28, 0.38), "tile", tint=(0.86, 0.86, 0.86), ground=1.0)
        m.box((cx0, oy, top + 0.5), (0.16, 0.16, 0.03), "stone_dark", tint=(0.15, 0.15, 0.15), ground=1.0, edges=False)
    m.smoke = [[cx0, 0.0, top + 0.55]]                    # (the chimney smoke's place: the level's builder puts the soft Niagara wisp there)
    # the woodpile under a lean-to on the west gable
    for i in range(4):
        for j in range(3 - (i // 2)):
            for k2 in range(2):
                y = -1.4 + j * 0.95 + (0.12 if i % 2 else 0.0)
                m.box((-hx - 0.55 - k2 * 0.36, y, 0.13 + i * 0.27), (0.34, 0.86, 0.28), "bark", tint=wood_tint(r, 0.8, 0.1), ground=0.85 if i == 0 else 1.0,
                      top="wood_end")
    for y in (-1.8, 1.0):
        beam(m, (-hx - 1.35, y, 0.0), (-hx - 1.35, y, 1.75), 0.16, 0.16, "wood_dark", wood_tint(r, 0.7))
    sub = Mesh("lean", seed=741)
    roof_slope(sub, sub.rng, -1.5, 2.1, -1.75, 0.0, 1.85, 2.45, moss=0.9)
    m.add(sub, (-hx, 0.0, 0.0), -90.0)
    # by the door: a bench, two barrels, a water butt, a cart wheel leaning on the wall, a lantern on a bracket
    m.box((0.35, -hy - 0.38, 0.46), (1.6, 0.36, 0.07), "plank", tint=wood_tint(r, 0.8), grain=True, ground=1.0)
    for x in (-0.3, 1.0):
        m.box((x, -hy - 0.38, 0.22), (0.1, 0.3, 0.44), "wood_dark", tint=wood_tint(r, 0.7), ground=0.8)
    for (bx, by, s) in ((2.75, -hy - 0.5, 0.9), (3.3, -hy - 0.95, 0.82)):
        m.add(A.get("SM_RD_Barrel"), (bx, by, 0.0), r.uniform(0, 90), s)
    m.box((-hx + 0.6, -hy - 0.5, 0.45), (0.7, 0.7, 0.9), "wood", tint=wood_tint(r, 0.7), ground=0.85)
    m.box((-hx + 0.6, -hy - 0.5, 0.91), (0.6, 0.6, 0.02), "stone_dark", tint=(0.2, 0.3, 0.34), ground=1.0, edges=False)
    for z in (0.25, 0.7):
        m.box((-hx + 0.6, -hy - 0.5, z), (0.74, 0.74, 0.05), "metal", tint=(0.55, 0.55, 0.55), ground=1.0)
    sub = Mesh("wh", seed=742)
    wheel(sub, (0, 0, 0), 0.62, 0.1, "x", "wood_dark", wood_tint(r, 0.75))
    m.add(sub, (hx + 0.12, 1.5, 0.62), 0.0, R=rot_y(-12.0))
    m.box((dx - 0.95, -hy - 0.18, 2.15), (0.08, 0.42, 0.08), "wood_dark", tint=wood_tint(r, 0.7), ground=1.0)
    chain(m, (dx - 0.95, -hy - 0.36, 2.12), 0.12, 0.06)
    lantern(m, (dx - 0.95, -hy - 0.36, 2.0), 0.7, 0.6)
    m.block((0, 0, 1.5), (W + 0.6, D + 0.6, 3.0))
    m.block((-hx - 0.9, -0.3, 0.9), (1.2, 3.4, 1.8))
    return m


# ------------------------------------------------------------------------------------------------ ruins
def ragged(seed, lo, hi, scale=1.6, gaps=()):
    """A broken wall's top: lo..hi metres, stepping by whole courses, with gaps (t0, t1, height) where it fell."""
    def f(t, L):
        n = K.value_noise(np.array([t]), np.array([seed * 3.1]), scale, seed, 2)[0]
        h = lo + (hi - lo) * n ** 1.3
        for (a, b, gh) in gaps:
            if a <= t <= b:
                h = min(h, gh)
        return h
    return f


def build_keep_ruin():
    """The old keep (local X along Keep Rock, the gate at -X): about 13 x 11 m."""
    m = Mesh("SM_RD_KeepRuin", seed=760)
    r = m.rng
    hx, hy = 6.5, 5.5
    walls = [((-hx, -hy), (hx, -hy), ragged(1, 1.2, 5.6, gaps=((7.0, 10.0, 0.4),))),
             ((hx, -hy), (hx, hy), ragged(2, 2.5, 6.4)),
             ((hx, hy), (-hx, hy), ragged(3, 1.6, 6.2, gaps=((1.0, 2.6, 0.8),))),
             ((-hx, hy), (-hx, -hy), ragged(4, 3.0, 5.0, gaps=((4.0, 7.0, 0.0),)))]            # (the gate's gap: the arch stands in it)
    for (p0, p1, top) in walls:
        course_wall(m, p0, p1, 0.0, 7.0, 1.1, r, top=top, holes=0.12, quoin=True, moss=0.35, base_moss=0.8, tint=0.88,
                    lengths=(0.5, 0.62, 0.75, 0.9, 1.1), courses=(0.38, 0.45, 0.5))
        L = math.hypot(p1[0] - p0[0], p1[1] - p0[1])
        for side in (-1, 1):
            vines_on(m, p0, p1, lambda t, top=top, L=L: top(t, L), side, r, every=1.8, share=0.35)
        for t in np.arange(0.5, L, 1.0):                   # blockers: the wall where it stands over a knee
            if top(t, L) > 0.5:
                d = (np.asarray(p1) - np.asarray(p0)) / L
                c = np.asarray(p0) + d * t
                m.block((c[0], c[1], 1.0), (1.05 if abs(d[0]) > 0.5 else 1.3, 1.3 if abs(d[0]) > 0.5 else 1.05, 2.0), 0.0)
    # the gateway arch in the west wall's gap
    gx = -hx
    for sy in (-1, 1):
        course_wall(m, (gx - 0.1, sy * 1.0), (gx - 0.1, sy * 1.75), 0.0, 3.0, 1.3, r, moss=0.3, base_moss=0.7, lengths=(0.75,))
    s, rise = 1.0, 1.0
    Rr = (s * s + rise * rise) / (2 * rise)
    zc = 3.0 + rise - Rr
    for i in range(7):
        a0, a1 = -math.pi / 2 + math.pi * i / 7, -math.pi / 2 + math.pi * (i + 1) / 7
        am = (a0 + a1) * 0.5
        chipped(m, (gx - 0.1, math.sin(am) * (Rr + 0.28), zc + math.cos(am) * (Rr + 0.28)), (1.3, (a1 - a0) * (Rr + 0.28) - 0.02, 0.56), "stone",
                R=rot_x(-math.degrees(am)), tint=stone_tint(r, 0.92), moss=0.5, chips=1, rng=r, cell=0.125, ground=1.0)
    course_wall(m, (gx - 0.1, -1.8), (gx - 0.1, 1.8), 3.0 + rise + 0.3, 0.9, 1.3, r, top=ragged(9, 0.2, 0.9), moss=0.5, lengths=(0.6, 0.75))
    # the corner tower's stump at +X +Y: an octagon of courses, slits, a broken crown
    tc = np.array([hx + 0.6, hy + 0.6])
    Rt = 2.6
    pts = [tc + Rt * np.array([math.cos(math.radians(22.5 + 45 * k)), math.sin(math.radians(22.5 + 45 * k))]) for k in range(8)]
    tops = [8.5, 9.4, 7.2, 5.0, 3.1, 6.0, 8.0, 9.0]
    for k in range(8):
        p0, p1 = pts[k], pts[(k + 1) % 8]
        h0, h1 = tops[k], tops[(k + 1) % 8]
        slit = lambda t, z, k=k: k in (0, 2, 6) and abs(t - 1.0) < 0.14 and (2.2 < z < 3.3 or 5.2 < z < 6.3)
        course_wall(m, p0, p1, 0.0, 9.5, 0.95, r, top=lambda t, L, h0=h0, h1=h1: h0 + (h1 - h0) * t / L - 0.3 * (t * (L - t)), skip=slit, moss=0.35, base_moss=0.9,
                    lengths=(0.5, 0.62, 0.75), courses=(0.4, 0.45))
        vines_on(m, p0, p1, lambda t, h0=h0, h1=h1, L=float(np.linalg.norm(p1 - p0)): h0 + (h1 - h0) * t / L - 0.3 * (t * (L - t)), 1, r, every=1.2, share=0.4)
    ore_heap(m, (tc[0], tc[1], 0.0), 1.4, 1.4, 0.8, 30, r, "stone", (0.2, 0.4))
    m.block((tc[0], tc[1], 1.5), (5.4, 5.4, 3.0))
    # the fallen wall: a spill of blocks out from the south wall's gap, rubble inside the keep, blocks lying about
    for k in range(26):
        x = r.uniform(0.5, 4.0) + 3.5
        y = -hy - r.uniform(0.3, 3.2)
        s = np.array([r.uniform(0.4, 0.95), r.uniform(0.35, 0.6), r.uniform(0.3, 0.5)])
        z = s[2] * 0.4 + max(0.0, 0.7 - abs(y + hy) * 0.25) * r.uniform(0.0, 1.0)
        chipped(m, (x, y, z), s, "stone", R=rot_z(r.uniform(0, 180)) @ rot_x(r.uniform(-15, 15)), tint=stone_tint(r, 0.9, 0.08), moss=r.uniform(0.1, 0.8), chips=2, rng=r,
                cell=0.0625 if s.min() < 0.4 else 0.125, ground=0.85)
    m.block((5.8, -hy - 1.6, 0.6), (4.0, 3.2, 1.2))
    for (cx, cy, rx, ry, hh, n) in ((2.5, 2.5, 1.6, 1.2, 0.9, 40), (-3.0, -2.6, 1.3, 1.0, 0.7, 30), (4.5, -3.8, 1.0, 0.9, 0.6, 20)):
        ore_heap(m, (cx, cy, 0.0), rx, ry, hh, n, r, "stone", (0.2, 0.42))
        m.block((cx, cy, 0.5), (rx * 2.0, ry * 2.0, 1.0))
    for (x, y, yaw) in ((-9.5, 3.5, 30.0), (-8.6, -4.8, 70.0), (9.0, -1.5, 15.0), (1.5, 8.2, 50.0)):
        chipped(m, (x, y, 0.24), (1.0, 0.56, 0.5), "stone", R=rot_z(yaw), tint=stone_tint(r, 0.92), moss=0.5, chips=2, rng=r, cell=0.125, ground=0.85)
        m.block((x, y, 0.4), (1.1, 1.1, 0.8), yaw)
    # a fallen column drum and the base of the old well in the courtyard
    for k in range(3):
        m.add(_drum(r), (-1.5 + k * 1.05, 1.3 + k * 0.2, 0.3), R=rot_z(15.0 + r.uniform(-10, 10)) @ rot_x(90.0))
    for a in range(8):
        an = math.radians(a * 45.0 + 22.5)
        chipped(m, (1.0 + math.cos(an) * 0.95, -1.4 + math.sin(an) * 0.95, 0.35), (0.62, 0.36, 0.7), "stone", R=rot_z(a * 45.0 + 22.5 + 90.0), tint=stone_tint(r, 0.88),
                moss=0.6, chips=1, rng=r, cell=0.0625, ground=0.8)
    m.box((1.0, -1.4, 0.68), (1.3, 1.3, 0.04), "stone_dark", tint=(0.06, 0.07, 0.08), ground=1.0, edges=False)
    m.block((1.0, -1.4, 0.5), (2.2, 2.2, 1.0))
    return m


def _drum(r):
    d = Mesh("drum", seed=int(r.integers(0, 1000)))
    for a in (0.0, 45.0):
        d.box((0, 0, 0), (0.62, 0.62 * 0.4142, 0.9), "stone", R=rot_z(a + 22.5), tint=stone_tint(r, 0.95), moss=0.5, ground=1.0)
        d.box((0, 0, 0), (0.62, 0.62 * 0.4142, 0.9), "stone", R=rot_z(a + 67.5), tint=stone_tint(r, 0.95), moss=0.5, ground=1.0)
    return d


def build_watchtower_ruin():
    """The watchtower on the far ridge: an octagon 6 m across, broken off at 9 to 14 m, slits, a doorway, rubble."""
    m = Mesh("SM_RD_WatchtowerRuin", seed=780)
    r = m.rng
    Rt = 3.1
    pts = [np.array([Rt * math.cos(math.radians(22.5 + 45 * k)), Rt * math.sin(math.radians(22.5 + 45 * k))]) for k in range(8)]
    tops = [13.8, 12.6, 11.0, 9.2, 8.6, 10.4, 12.9, 14.2]
    for k in range(8):
        p0, p1 = pts[k], pts[(k + 1) % 8]
        h0, h1 = tops[k], tops[(k + 1) % 8]
        L = float(np.linalg.norm(p1 - p0))
        door = lambda t, z, k=k: k == 5 and abs(t - L * 0.5) < 0.55 and z < 2.1
        slit = lambda t, z, k=k: k in (1, 3, 6) and abs(t - L * 0.5) < 0.12 and any(a < z < a + 1.0 for a in (3.0, 6.5, 10.0))
        course_wall(m, p0, p1, 0.0, 14.5, 1.0, r, top=lambda t, L, h0=h0, h1=h1: h0 + (h1 - h0) * t / L - 0.6 * math.sin(math.pi * t / L) * r.uniform(0.6, 1.4),
                    skip=lambda t, z, door=door, slit=slit: door(t, z) or slit(t, z), moss=0.3, base_moss=0.9, lengths=(0.5, 0.62, 0.75, 0.9),
                    courses=(0.42, 0.5))
        vines_on(m, p0, p1, lambda t, h0=h0, h1=h1, L=L: h0 + (h1 - h0) * t / L - 0.5, 1, r, every=1.4, share=0.35)
    ore_heap(m, (0.0, 0.0, 0.0), 1.8, 1.8, 1.1, 40, r, "stone", (0.25, 0.45))
    for k in range(34):                                     # the rubble ring at its foot
        a, d = r.uniform(0, 2 * math.pi), r.uniform(3.4, 6.5)
        s = np.array([r.uniform(0.35, 0.9), r.uniform(0.3, 0.6), r.uniform(0.25, 0.5)])
        chipped(m, (math.cos(a) * d, math.sin(a) * d, s[2] * 0.35), s, "stone", R=rot_z(r.uniform(0, 180)) @ rot_x(r.uniform(-15, 15)), tint=stone_tint(r, 0.9, 0.08),
                moss=r.uniform(0.2, 0.9), chips=2, rng=r, cell=0.0625 if s.min() < 0.4 else 0.125, ground=0.85)
    m.block((0, 0, 3.0), (7.0, 7.0, 6.0))
    return m


def build_sheepfold():
    """A dry-stone fold, 14 m across, a gap to the south-west; a timber lean-to shelter inside its north wall; hay.
    (8 Dec 2026, second pass, the owner: "a shed that has a floating roof": the first one's roof floated over posts that
    carried nothing, coping stones hung over a lower ragged top and the hay overlapped the wall. Now every part rests on
    the one under it, checked by Tools/redesign/prop_audit.py.)"""
    m = Mesh("SM_RD_Sheepfold", seed=800)
    r = m.rng
    Rf = 7.0
    n = 18
    sink = 0.2                                             # (the walls and posts go this far into the ground: no light under them)
    H = 1.02
    th = 0.62
    for k in range(n):
        a0, a1 = 2 * math.pi * k / n, 2 * math.pi * (k + 1) / n
        if 9 <= k <= 10:
            continue
        p0 = np.array([math.cos(a0), math.sin(a0)]) * Rf
        p1 = np.array([math.cos(a1), math.sin(a1)]) * Rf
        course_wall(m, p0, p1, -sink, H + sink, th, r, moss=0.5, base_moss=0.9, lengths=(0.32, 0.4, 0.5, 0.6), courses=(0.22, 0.26, 0.3), tint=0.86)
        c = (p0 + p1) * 0.5
        m.block((c[0], c[1], 0.6), (2.5, 0.8, 1.2), math.degrees(a0 + math.pi / n) + 90.0)
        # the coping: stones on edge across the wall, sitting on its top course, now and then one gone
        L = float(np.linalg.norm(p1 - p0))
        d = (p1 - p0) / L
        yaw = math.degrees(math.atan2(d[1], d[0]))
        t = 0.0
        while t < L - 0.12:
            w = min(float(r.choice([0.18, 0.22, 0.26, 0.3])), L - t)
            if r.random() > 0.08:
                hh = float(r.choice([0.26, 0.3, 0.34]))
                p = p0 + d * (t + w * 0.5)
                chipped(m, (p[0], p[1], H - 0.01 + hh * 0.5), (w - 0.015, th - 0.04, hh), "stone", R=rot_z(yaw + r.uniform(-4, 4)), tint=stone_tint(r, 0.9),
                        moss=float(np.clip(0.55 + r.uniform(-0.3, 0.3), 0, 1)), chips=1, rng=r, cell=0.0625, ground=1.0)
            t += w
    # the lean-to: four posts, a wall plate on each pair, rafters on the plates, a roof of boards on the rafters
    x0, x1 = -2.3, 2.3
    yf, yb = 3.9, 5.9                                      # the front and back plates (the fold's wall is ~6.7 m out here)
    zf = 2.05                                              # the front posts' tops
    pitch = math.radians(22.0)
    tp, cp = math.tan(pitch), math.cos(pitch)
    pw, plate, rd = 0.22, 0.18, 0.16                       # post, plate and rafter sizes
    zr = lambda y: zf + plate + (rd * 0.5) / cp + (y - yf) * tp           # the rafters' centre line
    zb = zr(yb) - (rd * 0.5) / cp - plate                  # the back posts' tops
    wood = lambda: wood_tint(r, 0.9, 0.08)
    for x in (x0 + 0.15, 0.0, x1 - 0.15):
        for (y, top) in ((yf, zf), (yb, zb)):
            m.box((x, y, (top - sink) * 0.5), (pw, pw, top + sink), "wood", tint=wood(), grain=True, ground=0.8)
            m.block((x, y, 1.0), (0.4, 0.4, 2.0))
    for (y, top) in ((yf, zf), (yb, zb)):                  # the plates, lying on the posts' tops
        m.box((0.0, y, top + plate * 0.5), (x1 - x0 + 0.2, plate, plate), "wood_dark", tint=wood_tint(r, 0.8, 0.06), grain=True, ground=1.0)
    ye, yr = yf - 0.45, yb + 0.25                          # the rafters run past the front plate (the eave) to the back plate's far side
    for x in np.linspace(x0, x1, 6):
        beam(m, (x, ye, zr(ye)), (x, yr, zr(yr)), 0.12, rd, "wood", wood_tint(r, 0.86, 0.08))
    for (x, y) in ((x0 + 0.15, yf), (x1 - 0.15, yf)):      # braces from the front posts to the plate
        beam(m, (x, y, zf - 0.55), (x + (0.45 if x < 0 else -0.45), y, zf - 0.02), 0.1, 0.1, "wood", wood_tint(r, 0.85, 0.08))
    line = lambda y: zr(y) + (rd * 0.5) / cp - 0.012      # the rafters' top: the boards' bed
    sub = Mesh("lt", seed=801)
    roof_slope(sub, sub.rng, x0 - 0.25, x1 + 0.25, ye, yr, line(ye), line(yr), slot="plank", moss=0.6)
    m.add(sub)
    # hay: bales stacked under the roof (a second row lying on the first), loose hay before them, a hay rack on the plate
    hay = lambda: np.array([1.12, 1.0, 0.62]) * r.uniform(0.92, 1.05)
    bw, bd, bh = 0.95, 0.5, 0.42
    for i, x in enumerate((-1.55, -0.55, 0.45)):
        m.box((x, 5.25, bh * 0.5 - 0.01), (bw - 0.02, bd, bh), "rope", R=rot_z(r.uniform(-3, 3)), tint=hay(), ground=0.9)
    for x in (-1.05, -0.05):
        m.box((x, 5.25, bh * 1.5 - 0.02), (bw - 0.02, bd, bh), "rope", R=rot_z(r.uniform(-3, 3)), tint=hay(), ground=1.0)
    m.box((1.5, 4.85, bh * 0.5 - 0.01), (bw - 0.02, bd, bh), "rope", R=rot_z(70.0), tint=hay(), ground=0.9)
    for k in range(14):
        m.box((r.uniform(-1.8, 1.6), r.uniform(4.2, 4.6), 0.03), (r.uniform(0.2, 0.45), r.uniform(0.15, 0.3), 0.06), "rope", R=rot_z(r.uniform(0, 180)),
              tint=hay() * 0.95, ground=1.0)
    m.block((-0.6, 5.25, 0.45), (3.0, 0.7, 0.9))
    # a stone trough by the gap, water in it
    tx, ty = -4.2, -3.2
    for (dx, dy, sx_, sy_) in ((0, -0.28, 1.5, 0.12), (0, 0.28, 1.5, 0.12), (-0.69, 0, 0.12, 0.44), (0.69, 0, 0.12, 0.44)):
        chipped(m, (tx + dx, ty + dy, 0.2), (sx_, sy_, 0.5), "stone", R=rot_z(30.0) if False else None, tint=stone_tint(r, 0.9), moss=0.4, chips=0, rng=r, cell=0.0625,
                ground=0.85)
    m.box((tx, ty, -0.02), (1.42, 0.46, 0.08), "stone", tint=stone_tint(r, 0.85), ground=1.0)
    m.box((tx, ty, 0.36), (1.26, 0.44, 0.02), "stone_dark", tint=(0.22, 0.32, 0.34), ground=1.0, edges=False)
    m.block((tx, ty, 0.3), (1.6, 0.8, 0.6))
    return m


# ------------------------------------------------------------------------------------------------ small props
def build_signpost():
    m = Mesh("SM_RD_Signpost", seed=820)
    r = m.rng
    m.box((0, 0, 1.3), (0.2, 0.2, 2.6), "wood_dark", tint=wood_tint(r, 0.72), grain=True, ground=0.75)
    m.box((0, 0, 2.63), (0.28, 0.28, 0.06), "wood_end", tint=wood_tint(r, 0.7), ground=1.0)
    for k, (z, yaw, L) in enumerate(((2.25, 20.0, 1.25), (1.85, 150.0, 1.1), (1.45, 260.0, 1.0))):
        Rr = rot_z(yaw)
        m.box(Rr @ np.array([L * 0.5 + 0.1, 0.0, 0.0]) + (0, 0, z), (L, 0.05, 0.26), "plank", R=Rr, tint=wood_tint(r, 0.84, 0.08), grain=True, ground=1.0)
        m.box(Rr @ np.array([L + 0.14, 0.0, 0.0]) + (0, 0, z), (0.18, 0.05, 0.18), "plank", R=Rr @ rot_y(45.0), tint=wood_tint(r, 0.84, 0.08), ground=1.0)
        for xx in np.arange(0.25, L - 0.1, 0.18):         # the carved letters: dark marks
            m.box(Rr @ np.array([xx, -0.03, 0.0]) + (0, 0, z + r.uniform(-0.04, 0.04)), (0.08, 0.01, 0.07), "stone_dark", R=Rr, tint=(0.25, 0.22, 0.2), ground=1.0, edges=False)
    for a in range(5):
        an = a * 72 + r.uniform(-20, 20)
        s = np.array([r.uniform(0.18, 0.3), r.uniform(0.14, 0.24), r.uniform(0.1, 0.18)])
        chipped(m, (math.cos(math.radians(an)) * 0.24, math.sin(math.radians(an)) * 0.24, s[2] * 0.4), s, "stone", R=rot_z(an), tint=stone_tint(r, 0.9), moss=0.5, chips=1,
                cell=0.0625, ground=0.8)
    m.block((0, 0, 1.0), (0.5, 0.5, 2.0))
    return m


def build_rails():
    """A 4 m length of mine track along +X: sleepers sunk in the ground, two timber rails capped with iron."""
    m = Mesh("SM_RD_Rails", seed=830)
    r = m.rng
    for x in np.arange(-1.85, 2.0, 0.62):
        m.box((x + r.uniform(-0.04, 0.04), r.uniform(-0.03, 0.03), 0.03), (0.2, 1.3 + r.uniform(-0.06, 0.06), 0.1), "wood_dark", R=rot_z(r.uniform(-4, 4)),
              tint=wood_tint(r, 0.68, 0.12), grain=True, ground=0.8)
    for sy in (-1, 1):
        m.box((0, sy * 0.38, 0.11), (4.0, 0.1, 0.08), "wood_dark", tint=wood_tint(r, 0.62), grain=True, ground=1.0)
        m.box((0, sy * 0.38, 0.145), (4.0, 0.06, 0.012), "metal", tint=(0.72, 0.7, 0.68), ground=1.0)
    return m


def build_spoil(v=0):
    """A heap of the mine's spoil: broken grey stone in a mound, a few big lumps."""
    m = Mesh("SM_RD_Spoil_%s" % "AB"[v], seed=840 + v)
    r = m.rng
    rx, ry, h = ((2.2, 1.6, 1.3), (1.6, 1.3, 0.95))[v]
    ore_heap(m, (0, 0, 0.0), rx, ry, h, (150, 90)[v], r, "stone", (0.16, 0.34))
    for k in range(4):
        a = r.uniform(0, 2 * math.pi)
        s = np.array([r.uniform(0.4, 0.7), r.uniform(0.35, 0.55), r.uniform(0.3, 0.45)])
        chipped(m, (math.cos(a) * rx * 0.8, math.sin(a) * ry * 0.8, s[2] * 0.4), s, "stone", R=rot_z(r.uniform(0, 180)), tint=stone_tint(r, 0.86), moss=0.2, chips=2, rng=r,
                cell=0.0625, ground=0.85)
    m.block((0, 0, h * 0.5), (rx * 1.8, ry * 1.8, h))
    return m


def build_pine(v=0, part="both"):
    """A conifer of the high slopes, to the detail of the game's broadleaf trees (owner, 11 Dec 2026; rdtrees.py):
    a straight trunk of 12.5 cm voxels in red-brown bark plates with a root flare, stepped roots and a few dead stubs;
    tiers of drooping boughs (each tier a core and six to eight boughs that reach out at their own length and droop
    at the tip, so the outline is ragged, not square plates), narrowing to a spire. 25 cm needle cubes, each shaded
    by the sky it sees (T_RD_needles over it: MI_RD_needles), rims cut into 12.5 cm lace. Heights, spreads, pivot and
    the trunk's blocker as before (A 11 m, B 8.5 m, C 14 m)."""
    import rdtrees as RT
    name = "SM_RD_Pine_%s" % "ABC"[v] + {"trunk": "_Trunk", "leaves": "_Leaves", "both": ""}[part]
    m = Mesh(name, seed=860 + v)
    r = np.random.default_rng(860 + v)
    H = (11.0, 8.5, 14.0)[v]
    R0 = (2.6, 2.1, 3.0)[v]
    z0 = 2.8                                                    # (the lowest tier: its drooping tips stay over a unit's head)
    top = H * 0.7
    lean = np.array([r.uniform(-0.03, 0.03), r.uniform(-0.03, 0.03)])
    path = [(0.0, 0.0, -0.3), (lean[0] * top * 0.5 + r.uniform(-0.03, 0.03), lean[1] * top * 0.5 + r.uniform(-0.03, 0.03), top * 0.5), (lean[0] * top, lean[1] * top, top)]
    tiers = (7, 6, 9)[v]
    plan = []
    for k in range(tiers):                                      # (the same draws whichever part is built)
        t = k / float(tiers)
        z = z0 + (H - z0 - 1.4) * t + r.uniform(-0.12, 0.12)
        R = R0 * (1.0 - t) ** 0.85 + 0.3
        nb = int(r.integers(6, 9)) if R > 1.3 else 5
        a0 = r.uniform(0, 2 * math.pi)
        boughs = []
        for b in range(nb):
            a = a0 + (b + r.uniform(-0.3, 0.3)) * 2 * math.pi / nb
            boughs.append((a, R * r.uniform(0.84, 1.08), math.radians(r.uniform(4, 10) if k == 0 else r.uniform(10, 22))))
        plan.append((z, R, boughs, r.uniform(-0.04, 0.04)))
    if part in ("trunk", "both"):
        W = RT.Wood((-1.6, -1.6, -0.3), (1.6, 1.6, top + 0.2), 870 + v, RT.PINE_BARK)
        W.column(path, 0.36, 0.15, flare=(0.7, 0.35, 0.15), twist=0.04)
        W.roots((0.0, 0.0), 0.36, n=4, steps=(0.375, 0.25, 0.125), w=0.25, step=0.25)
        for k in range(3):                                      # dead stubs under the lowest tier
            a = r.uniform(0, 2 * math.pi)
            W.stub((0.0, 0.0, r.uniform(1.0, z0 - 0.3)), (math.cos(a), math.sin(a), 0.3), r.uniform(0.45, 0.7), 0.125)
        for (z, R, boughs, tone) in plan:                       # the boughs' wood, where it shows under a tier
            if z > top:
                break
            for (a, L, droop) in boughs[::2]:
                d = np.array([math.cos(a) * math.cos(droop), math.sin(a) * math.cos(droop), -math.sin(droop)])
                W.limb((0.0, 0.0, z - 0.15), d * L * 0.55 + (0, 0, z - 0.15), 0.25, 0.125, climb=1.0, step=1)
        RT.mesh_grid(m, W.g, "pinebark", edges=True, face=RT.bark_faces())
        m.block((0, 0, 1.0), (0.7, 0.7, 2.0))
    if part in ("leaves", "both"):
        C = RT.Crown((-R0 - 1.6, -R0 - 1.6, z0 - 2.0), (R0 + 1.6, R0 + 1.6, H + 0.6), 880 + v)
        for (z, R, boughs, tone) in plan:
            C.pad((0, 0, z + 0.1), (R * 0.5, R * 0.5, 0.42), p=2.4, pz=2.2, flat=0.6, tone=tone)              # the tier's core
            C.pad((0, 0, z + 0.42), (R * 0.3, R * 0.3, 0.36), p=2.2, pz=2.0, tone=tone + 0.05)                # its shoulder
            for (a, L, droop) in boughs:
                d = np.array([math.cos(a) * math.cos(droop), math.sin(a) * math.cos(droop), -math.sin(droop)])
                Rm = RT.turn_to(d)
                C.pad(d * L * 0.52 + (0, 0, z), (L * 0.52, max(0.45, L * 0.24), 0.3), R=Rm, p=2.3, pz=2.4, flat=0.5, tone=tone)
                C.pad(d * L * 0.98 + (0, 0, z - 0.12), (0.4, 0.32, 0.28), R=Rm, p=2.2, pz=2.2, tone=tone - 0.04)   # the drooping tip
        zl = plan[-1][0]
        C.pad((0, 0, (zl + H) * 0.5), (0.6, 0.6, (H - zl) * 0.5 + 0.2), p=2.0, pz=1.3, tone=0.08)                # the spire
        C.pad((0, 0, H - 0.05), (0.2, 0.2, 0.5), p=2.0, pz=2.0, tone=0.1)
        C.solidify(noise=0.28, scale=4.0)
        C.ragged(top=0.03, side=0.05, under=0.2, edge=0.26, strays=0.03, hang=0.16, floor=1.8)
        C.shade(RT.PINE_RAMP, jitter=0.24)
        RT.mesh_grid(m, C.lace(share=0.22, keep=0.7, tabs=0.05), "needles", face=RT.leaf_faces())
    return m


def build_boulder(v=0):
    """A big weathered rock (1.2 to 2.6 m): one to three turned chipped blocks, mossy on top."""
    m = Mesh("SM_RD_Boulder_%s" % "ABC"[v], seed=880 + v)
    r = m.rng
    n = (1, 2, 3)[v]
    for i in range(n):
        s = np.array([r.uniform(1.1, 2.2), r.uniform(0.9, 1.6), r.uniform(0.8, 1.5)]) * (1.0 - 0.25 * i)
        a = r.uniform(0, 2 * math.pi)
        d = 0.0 if i == 0 else r.uniform(0.7, 1.2)
        R = rot_z(r.uniform(0, 180)) @ rot_x(r.uniform(-10, 10)) @ rot_y(r.uniform(-10, 10))
        chipped(m, (math.cos(a) * d, math.sin(a) * d, s[2] * 0.4), s, "stone", R=R, tint=stone_tint(r, 0.86, 0.08), moss=r.uniform(0.4, 0.9), chips=4, rng=r, cell=0.25,
                ground=0.8)
    lo, hi = m.bounds()
    m.block(((lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5, 0.8), (hi[0] - lo[0], hi[1] - lo[1], 1.6))
    return m


def build_rowboat():
    """A rowboat drawn up on the beach: planked sides, thwarts, oars inside; heeled over a little."""
    m = Mesh("SM_RD_Rowboat", seed=900)
    r = m.rng
    L, W = 3.8, 1.3
    sub = Mesh("hull", seed=901)
    for k, (z, w) in enumerate(((0.12, 0.55), (0.3, 0.95), (0.48, 1.25))):
        for sy in (-1, 1):
            for i in range(5):
                x0, x1 = -L * 0.5 + i * L / 5, -L * 0.5 + (i + 1) * L / 5
                taper = lambda x: 1.0 - (abs(x) / (L * 0.5)) ** 2.2
                y0, y1 = sy * w * 0.5 * taper(x0), sy * w * 0.5 * taper(x1)
                beam(sub, (x0, y0, z), (x1, y1, z), 0.06, 0.2, "plank", wood_tint(r, 0.78, 0.08))
    sub.box((0, 0, 0.05), (L - 0.6, 0.45, 0.08), "plank", tint=wood_tint(r, 0.7), grain=True, ground=1.0)
    for x in (-0.6, 0.5):
        sub.box((x, 0, 0.42), (0.22, 1.1, 0.05), "plank", tint=wood_tint(r, 0.82), grain=True, ground=1.0)
    for sy in (-1, 1):
        beam(sub, (-1.3, sy * 0.25, 0.25), (1.2, sy * 0.15, 0.3), 0.05, 0.05, "wood", wood_tint(r, 0.88))
        sub.box((1.25, sy * 0.15, 0.3), (0.4, 0.14, 0.02), "wood", tint=wood_tint(r, 0.88), ground=1.0)
    m.add(sub, R=rot_x(8.0))
    m.block((0, 0, 0.4), (L, W, 0.8))
    return m


def build_woodpile():
    m = Mesh("SM_RD_Woodpile", seed=920)
    r = m.rng
    for i in range(4):
        for j in range(5 - i):
            m.box(((j - (4 - i) * 0.5) * 0.36, 0.0, 0.17 + i * 0.3), (0.32, 1.0 + r.uniform(-0.08, 0.08), 0.28), "bark", R=rot_z(90.0 + r.uniform(-3, 3)),
                  tint=wood_tint(r, 0.8, 0.1), ground=0.85 if i == 0 else 1.0, top="wood_end")
    m.box((0.95, 0.3, 0.4), (0.5, 0.5, 0.8), "wood_end", tint=wood_tint(r, 0.75), ground=0.85)
    m.box((0.95, 0.3, 0.82), (0.05, 0.6, 0.05), "metal", R=rot_x(30.0), tint=(0.7, 0.7, 0.7), ground=1.0)
    m.block((0, 0, 0.6), (2.2, 1.2, 1.2))
    return m


KINDS = {
    "SM_RD_ArchBridge": (build_bridge, "complex"), "SM_RD_FootBridge": (build_footbridge, "complex"), "SM_RD_Cottage": (build_cottage, "boxes"),
    "SM_RD_KeepRuin": (build_keep_ruin, "boxes"), "SM_RD_WatchtowerRuin": (build_watchtower_ruin, "none"), "SM_RD_Sheepfold": (build_sheepfold, "boxes"),
    "SM_RD_Signpost": (build_signpost, "boxes"), "SM_RD_Rails": (build_rails, "none"), "SM_RD_Rowboat": (build_rowboat, "boxes"), "SM_RD_Woodpile": (build_woodpile, "boxes"),
}
for _v in range(2):
    KINDS["SM_RD_Spoil_%s" % "AB"[_v]] = (lambda v=_v: build_spoil(v), "boxes")
for _v in range(3):
    KINDS["SM_RD_Boulder_%s" % "ABC"[_v]] = (lambda v=_v: build_boulder(v), "boxes")
    KINDS["SM_RD_Pine_%s_Trunk" % "ABC"[_v]] = (lambda v=_v: build_pine(v, "trunk"), "complex")      # (a trunk stops a unit, as the game's trees')
    KINDS["SM_RD_Pine_%s_Leaves" % "ABC"[_v]] = (lambda v=_v: build_pine(v, "leaves"), "none")
A.KINDS.update(KINDS)                                       # (rdassets.get() knows them too: the plan bakes some)


def main(argv):
    names = [a for a in argv if not a.startswith("--")] or sorted(KINDS)
    total = 0
    for n in names:
        m = A.get(n)
        meta = m.export(collision=KINDS[n][1], extra={"smoke": getattr(m, "smoke", [])} if getattr(m, "smoke", None) else None)
        total += meta["quads"]
        lo, hi = meta["bounds"]
        print("%-24s %6d quads  %.2f x %.2f x %.2f m  %d lamps%s" % (n, meta["quads"], hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], len(meta["lights"]),
                                                                    "  %d blockers" % meta["blockers"] if meta.get("blockers") else ""))
    print("%d meshes, %d quads" % (len(names), total))
    if "--preview" in argv:
        import rdpreview as RP
        out = os.path.join(K.OUT, "Previews")
        os.makedirs(out, exist_ok=True)
        for n in names:
            m = A.get(n)
            lo, hi = m.bounds()
            c = (lo + hi) * 0.5
            size = float(np.max(hi - lo))
            cam = RP.camera(c + np.array([-0.9, -1.6, 0.75]) * size * 0.95, c, 40.0, (640, 400))
            RP.render([m], cam, os.path.join(out, "hc_%s.png" % n), sun=(0.6, -0.5, 0.62))
        print("previews in", out)


if __name__ == "__main__":
    main(sys.argv[1:])
