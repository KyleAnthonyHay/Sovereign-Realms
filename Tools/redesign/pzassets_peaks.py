#!/usr/bin/env python3
"""Baal-Perazim, the PEAKS region's own props (the `peaks` agent's; Docs/UE59/PERAZIM.md, "The contract"), built with
the redesign's kit: SourceArt/Redesign/Meshes/SM_RD_*.glb.

    Tools/.venv/Scripts/python.exe Tools/redesign/pzassets_peaks.py [name ...] [--preview]

  SM_RD_LongBridge     the long timber bridge over the gorge (perazim_shared.LONG_BRIDGE: 52.5 m). It replaces the first
                       build of Tools/redesign/pzassets.py (run THIS file after that one, never that one after this):
                       a plank deck on a timber truss, two braced trestle towers on stone piers on the gorge's floor
                       (perazim_peaks.PADS levels the ground under them: nothing of it stands through rock), strut
                       fans from the towers and from the two stone abutments in the gorge's walls, post-and-rail
                       sides, a gate of posts at each end
  SM_RD_PzSnow_A / _B  a drift of old snow (the couloirs and the shaded ledges under the snow line; no collision)
Length along X, origin the deck's middle on its top (as hcassets' bridges). The bridge's collision = its faces (the
deck is walked on), a blocker along each side.
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K  # noqa: E402
import rdassets as A  # noqa: E402
import perazim_shared as S  # noqa: E402
from rdkit import Mesh, rot_z  # noqa: E402
from rdassets import beam, wood_tint, stone_tint, chipped  # noqa: E402

LONG_L = math.hypot(S.LONG_BRIDGE["b"][0] - S.LONG_BRIDGE["a"][0], S.LONG_BRIDGE["b"][1] - S.LONG_BRIDGE["a"][1])
LONG_W = 4.4
# the gorge under the bridge, along the deck (x from its middle; perazim_peaks cuts it so): the west wall's brink, the
# towers, the east wall's brink; the piers' ground (perazim_peaks.PADS) under the deck's top
RIM_W, RIM_E = -22.6, 19.4
TOWERS = (-12.5, 9.5)
PIER_GROUND = 12.0                                         # the deck is 36 m, the piers' pads 24 m
PIER_TOP = 8.6                                             # a pier's top under the deck's top (it stands 3.4 m out of the ground)


def masonry(m, r, c, size, tint=0.86, course=0.62):
    """A pier of coursed stone: blocks in courses, the joints broken, each a little off the face."""
    (cx, cy, cz), (sx, sy, sz) = c, size
    z = cz - sz * 0.5
    k = 0
    while z < cz + sz * 0.5 - 1e-6:
        hgt = min(course * float(r.choice([0.85, 1.0, 1.0, 1.2])), cz + sz * 0.5 - z)
        if cz + sz * 0.5 - (z + hgt) < 0.3:
            hgt = cz + sz * 0.5 - z
        x = cx - sx * 0.5 + (0.0 if k % 2 else -0.45)
        while x < cx + sx * 0.5 - 1e-6:
            bw = float(r.choice([0.9, 1.1, 1.3, 1.5]))
            x0, x1 = max(x, cx - sx * 0.5), min(x + bw, cx + sx * 0.5)
            x += bw
            if x1 - x0 < 0.2:
                continue
            for sgn in (-1, 1):
                d = sy * 0.5
                chipped(m, ((x0 + x1) * 0.5, cy + sgn * d * 0.5, z + hgt * 0.5), (x1 - x0 - 0.02, d + float(r.uniform(-0.05, 0.07)), hgt - 0.02), "stone",
                        tint=stone_tint(r, tint, 0.07, 0.03), moss=float(np.clip(0.25 - 0.08 * (z - (cz - sz * 0.5)) + r.uniform(-0.2, 0.15), 0, 1)), chips=int(r.choice([0, 1, 1, 2])), rng=r,
                        cell=0.25, ground=1.0)
        z += hgt
        k += 1


def build_long_bridge():
    L, W = LONG_L, LONG_W
    m = Mesh("SM_RD_LongBridge", seed=821)
    r = np.random.default_rng(821)
    hw = W * 0.5
    rail = 1.1
    # ---- the deck: planks across, each its own width, tint and a finger's lift
    x = -L * 0.5
    while x < L * 0.5 - 0.02:
        pw = min(float(r.choice([0.28, 0.32, 0.36, 0.42])), L * 0.5 - x)
        m.box((x + pw * 0.5, 0.0, -0.045 + float(r.uniform(-0.006, 0.006))), (pw - 0.016, W - 0.5 + float(r.uniform(-0.06, 0.06)), 0.09), "wood",
              tint=wood_tint(r, 0.9, 0.1), grain=True, ground=1.0)
        x += pw
    # ---- under it: two stringers, cross beams every 2.2 m, a kerb beam along each side
    for sy in (-1, 1):
        beam(m, (-L * 0.5, sy * (hw - 0.75), -0.27), (L * 0.5, sy * (hw - 0.75), -0.27), 0.32, 0.36, tint=wood_tint(r, 0.72, 0.05))
        beam(m, (-L * 0.5, sy * (hw - 0.2), 0.07), (L * 0.5, sy * (hw - 0.2), 0.07), 0.2, 0.16, tint=wood_tint(r, 0.8, 0.05))
    for xx in np.arange(-L * 0.5 + 1.1, L * 0.5 - 0.5, 2.2):
        beam(m, (xx, -hw + 0.1, -0.52), (xx, hw - 0.1, -0.52), 0.2, 0.16, tint=wood_tint(r, 0.7, 0.06), up=(1, 0, 0))
    # ---- the truss under the deck, from wall to wall: a bottom chord 1.9 m down, posts and diagonals that lean to the
    # nearest support (a Howe truss, as a timber bridge of this length is built)
    sup = [RIM_W + 0.6, TOWERS[0], TOWERS[1], RIM_E - 0.6]
    zc = -2.2
    for sy in (-1, 1):
        y = sy * (hw - 0.75)
        beam(m, (sup[0], y, zc), (sup[-1], y, zc), 0.24, 0.26, tint=wood_tint(r, 0.68, 0.05))
        for a, b in zip(sup[:-1], sup[1:]):
            n = max(2, int(round((b - a) / 3.4)))
            xs = [a + (b - a) * k / n for k in range(n + 1)]
            for k, xx in enumerate(xs):
                beam(m, (xx, y, -0.45), (xx, y, zc), 0.16, 0.18, tint=wood_tint(r, 0.72, 0.06), up=(1, 0, 0))
                if k < n:
                    up_at = xx if k < n / 2.0 else xs[k + 1]                        # (the diagonal's top is on the side of the nearer support)
                    lo_at = xs[k + 1] if k < n / 2.0 else xx
                    beam(m, (lo_at, y - sy * 0.05, zc + 0.1), (up_at, y - sy * 0.05, -0.5), 0.12, 0.16, tint=wood_tint(r, 0.76, 0.06), up=(0, 1, 0))
    for xx in np.arange(sup[0], sup[-1] + 0.1, (sup[-1] - sup[0]) / 12.0):
        beam(m, (xx, -hw + 0.6, zc), (xx, hw - 0.6, zc), 0.14, 0.16, tint=wood_tint(r, 0.7, 0.06), up=(1, 0, 0))
    # ---- the towers: two bents of raked posts 2.6 m apart on a stone pier, girts, cross braces both ways, and a fan of
    # struts up to the truss on each side
    for xt in TOWERS:
        top, foot = -0.45, -PIER_TOP
        hgt = top - foot
        for dx in (-1.3, 1.3):
            xb = xt + dx
            for sy in (-1, 1):
                beam(m, (xb, sy * (hw - 0.75), top), (xb + 0.25 * np.sign(dx), sy * (hw - 0.75 + 0.085 * hgt), foot), 0.36, 0.36, tint=wood_tint(r, 0.68, 0.06), up=(1, 0, 0))
            beam(m, (xb, -hw + 0.3, top - 0.17), (xb, hw - 0.3, top - 0.17), 0.3, 0.34, tint=wood_tint(r, 0.7, 0.05), up=(1, 0, 0))
            z, k = top - 0.9, 0
            while z - 2.6 > foot + 0.2:
                w0 = hw - 0.75 + 0.085 * (top - z)
                w1 = hw - 0.75 + 0.085 * (top - z + 2.6)
                s = 1 if k % 2 else -1
                off = 0.21 * np.sign(dx)
                beam(m, (xb + off, s * w0, z), (xb + off, -s * w1, z - 2.6), 0.12, 0.2, tint=wood_tint(r, 0.76, 0.06), up=(1, 0, 0))
                beam(m, (xb - off, -w1 - 0.2, z - 2.6), (xb - off, w1 + 0.2, z - 2.6), 0.14, 0.22, tint=wood_tint(r, 0.72, 0.06), up=(1, 0, 0))
                z -= 2.6
                k += 1
        for sy in (-1, 1):                                                           # (the two bents tied along the bridge)
            z, k = top - 0.9, 0
            while z - 2.6 > foot + 0.2:
                w0 = sy * (hw - 0.75 + 0.085 * (top - z) + 0.2)
                w1 = sy * (hw - 0.75 + 0.085 * (top - z + 2.6) + 0.2)
                s = 1 if k % 2 else -1
                beam(m, (xt - s * 1.3, w0, z), (xt + s * 1.5, w1, z - 2.6), 0.12, 0.18, tint=wood_tint(r, 0.74, 0.06), up=(0, 1, 0))
                beam(m, (xt - 1.75, w1, z - 2.6), (xt + 1.75, w1, z - 2.6), 0.14, 0.2, tint=wood_tint(r, 0.72, 0.06), up=(0, 1, 0))
                z -= 2.6
                k += 1
            # the struts: from the tower, 5.2 m down, up to the bottom chord 4.5 and 7.5 m out on each side
            y = sy * (hw - 0.75)
            for side in (-1, 1):
                for reach, zf in ((4.6, -5.6), (7.6, -6.8)):
                    xe = xt + side * (1.3 + reach)
                    if RIM_W + 1.0 < xe < RIM_E - 1.0:
                        beam(m, (xt + side * 1.4, y + sy * 0.085 * (-0.45 - zf), zf), (xe, y, zc - 0.05), 0.2, 0.24, tint=wood_tint(r, 0.7, 0.06), up=(0, 1, 0))
        # the pier: coursed stone, a cap course, its foot in the ground
        masonry(m, r, (xt, 0.0, -(PIER_TOP + PIER_GROUND + 2.0) * 0.5), (5.2, W + 2.6, PIER_GROUND + 2.0 - PIER_TOP))
        m.box((xt, 0.0, -PIER_TOP + 0.1), (5.6, W + 3.0, 0.28), "stone", tint=stone_tint(r, 0.92, 0.04, 0.03), ground=1.0)
    # ---- the abutments: coursed stone built against each wall of the gorge under the deck's end, struts from them
    for xr, sg in ((RIM_W, 1.0), (RIM_E, -1.0)):
        # (12.6 m wide and 9 m down: the bake stands no rock facing within 4 m of a bridge's line, so the wall under each
        # end of the deck is this masonry and not bare earth; 0.6 m proud of the brink, 3 m into the rock)
        masonry(m, r, (xr - sg * 1.2, 0.0, -5.0), (3.6, W + 8.2, 9.0))
        m.box((xr - sg * 1.1, 0.0, -0.5), (4.0, W + 8.6, 0.26), "stone", tint=stone_tint(r, 0.92, 0.04, 0.03), ground=1.0)
        for sy in (-1, 1):
            y = sy * (hw - 0.75)
            beam(m, (xr + sg * 0.3, y, -5.4), (xr + sg * 5.0, y, zc - 0.05), 0.2, 0.24, tint=wood_tint(r, 0.7, 0.06), up=(0, 1, 0))
    # ---- the sides: posts, a top rail, a mid rail and a low rail, a cross in every third bay; a gate of tall posts
    # with a beam and lantern arms at each end
    px = np.arange(-L * 0.5 + 0.3, L * 0.5 - 0.2, 2.2)
    px = np.append(px, L * 0.5 - 0.3)
    for sy in (-1, 1):
        y = sy * (hw - 0.2)
        for k, xx in enumerate(px):
            m.box((xx, y, rail * 0.5 + 0.02), (0.16, 0.16, rail + 0.04), "wood", tint=wood_tint(r, 0.78, 0.07), grain=True, ground=0.9)
            if k + 1 < len(px):
                x2 = px[k + 1]
                beam(m, (xx, y, rail - 0.06 + float(r.uniform(-0.02, 0.02))), (x2, y, rail - 0.06 + float(r.uniform(-0.02, 0.02))), 0.1, 0.12, tint=wood_tint(r, 0.84, 0.07))
                beam(m, (xx, y, rail * 0.55), (x2, y, rail * 0.55 + float(r.uniform(-0.02, 0.02))), 0.08, 0.1, tint=wood_tint(r, 0.8, 0.07))
                if k % 3 == 1:
                    beam(m, (xx, y, 0.2), (x2, y, rail - 0.16), 0.06, 0.08, tint=wood_tint(r, 0.8, 0.07))
                    beam(m, (xx, y, rail - 0.16), (x2, y, 0.2), 0.06, 0.08, tint=wood_tint(r, 0.8, 0.07))
        m.block((0.0, y, rail * 0.5), (L, 0.3, rail))
    for xe in (-L * 0.5 + 0.5, L * 0.5 - 0.5):
        for sy in (-1, 1):
            y = sy * (hw + 0.02)
            m.box((xe, y, 1.9), (0.3, 0.3, 3.9), "wood", tint=wood_tint(r, 0.7, 0.05), grain=True, ground=0.9)
            m.box((xe, y, 3.9), (0.42, 0.42, 0.14), "wood", tint=wood_tint(r, 0.62, 0.05), ground=1.0)
            beam(m, (xe, y, 2.5), (xe, y - sy * 0.9, 3.4), 0.12, 0.14, tint=wood_tint(r, 0.72, 0.06), up=(1, 0, 0))
        beam(m, (xe, -hw - 0.3, 3.55), (xe, hw + 0.3, 3.55), 0.26, 0.3, tint=wood_tint(r, 0.68, 0.05), up=(1, 0, 0))
    return m


def build_snow(v=0):
    """A drift of old snow, about 7 x 5 m: slabs a hand to two thick that overlap, thin at the rim."""
    m = Mesh("SM_RD_PzSnow_%s" % "AB"[v], seed=830 + v)
    r = np.random.default_rng(830 + v)
    n = 9 if v == 0 else 6
    for k in range(n):
        a = r.uniform(0, 2 * math.pi)
        d = r.uniform(0.0, 2.2 if v == 0 else 1.4) * (k > 0)
        sx, sy = r.uniform(1.6, 3.4), r.uniform(1.2, 2.6)
        t = 0.34 - 0.07 * d + r.uniform(-0.04, 0.04)
        m.box((d * math.cos(a), d * math.sin(a) * 0.75, t * 0.5 - 0.12), (sx, sy, t + 0.24), "far_snow", R=rot_z(r.uniform(0, 180.0)), edges=False, ground=1.0, skip=("-z",))
    return m


KINDS = {"SM_RD_LongBridge": (build_long_bridge, "complex"), "SM_RD_PzSnow_A": (lambda: build_snow(0), "none"), "SM_RD_PzSnow_B": (lambda: build_snow(1), "none")}
A.KINDS.update(KINDS)                                       # (rdassets.get() knows them too; the long bridge's is this one from now on)
A._cache.pop("SM_RD_LongBridge", None)


def main(argv):
    names = [a for a in argv if not a.startswith("--")] or sorted(KINDS)
    total = 0
    for n in names:
        m = A.get(n)
        meta = m.export(collision=KINDS[n][1])
        total += meta["quads"]
        lo, hi = meta["bounds"]
        print("%-24s %6d quads  %.2f x %.2f x %.2f m%s" % (n, meta["quads"], hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], "  %d blockers" % meta["blockers"] if meta.get("blockers") else ""))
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
            cam = RP.camera(c + np.array([-0.35, -1.2, 0.3]) * size * 0.8, c, 40.0, (1280, 620))
            RP.render([m], cam, os.path.join(out, "pz_%s.png" % n), sun=(0.6, -0.5, 0.62))
        print("previews in", out)


if __name__ == "__main__":
    main(sys.argv[1:])
