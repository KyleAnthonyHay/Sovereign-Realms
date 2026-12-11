#!/usr/bin/env python3
"""Baal-Perazim's own props, built with the redesign's kit (rdkit, rdassets' helpers): SourceArt/Redesign/Meshes/SM_RD_*.glb.

    Tools/.venv/Scripts/python.exe Tools/redesign/pzassets.py [name ...] [--preview]

  SM_RD_LongBridge     the long timber bridge over the gorge (perazim_shared.LONG_BRIDGE: 52.5 m): a plank deck on two
                       stringers, trestle bents with braces standing down into the gorge, post-and-rail sides
  SM_RD_PlankBridge    a plank bridge over the river (12.5 m; scaled a little along its length to each crossing)
  SM_RD_ZigPier        player two's zig-zag pier over the sea (phase 3; perazim_plan.PIER1): a walked plank deck on piles
  SM_RD_Wharf          the timber wharf at its end: planks, sheet planking, piles (dressing over the wharf's ground)
Length along X, origin the deck's middle on its top (as hcassets' bridges). Collision = their faces (the deck is walked
on), a blocker along each side. A FIRST BUILD (phase 1, the lead): the `peaks` agent owns the long bridge from here, the
`coast` agent the plank bridge.
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K  # noqa: E402
import rdassets as A  # noqa: E402
import hcassets as HA  # noqa: E402,F401  (the pines, boulders, rails ... this map places too)
import perazim_shared as S  # noqa: E402
from rdkit import Mesh, rot_z  # noqa: E402
from rdassets import beam, wood_tint  # noqa: E402

LONG_L = math.hypot(S.LONG_BRIDGE["b"][0] - S.LONG_BRIDGE["a"][0], S.LONG_BRIDGE["b"][1] - S.LONG_BRIDGE["a"][1])
LONG_W, PLANK_L, PLANK_W = 4.4, 12.5, 3.6
# a bridge's walkway as Tools/redesign/walkways.py takes it: (half its width between the rails, half its whole width)
DECKS = {"SM_RD_LongBridge": (LONG_W * 0.5 - 0.3, LONG_W * 0.5), "SM_RD_PlankBridge": (PLANK_W * 0.5 - 0.25, PLANK_W * 0.5)}


def timber_bridge(name, L, W, seed, bents, drop, rail=1.05, sag=0.0):
    """bents: the x of every trestle; drop: how far its posts go down under the deck."""
    m = Mesh(name, seed=seed)
    r = np.random.default_rng(seed)
    hw = W * 0.5
    # the deck: planks across, each its own width, tint and a finger's lift
    x = -L * 0.5
    while x < L * 0.5 - 0.02:
        pw = min(float(r.choice([0.28, 0.32, 0.36, 0.42])), L * 0.5 - x)
        m.box((x + pw * 0.5, 0.0, -0.045 + float(r.uniform(-0.006, 0.006))), (pw - 0.016, W - 0.5 + float(r.uniform(-0.06, 0.06)), 0.09), "wood",
              tint=wood_tint(r, 0.9, 0.1), grain=True, ground=1.0)
        x += pw
    # the stringers under it, a kerb beam along each side
    for sy in (-1, 1):
        beam(m, (-L * 0.5, sy * (hw - 0.75), -0.26), (L * 0.5, sy * (hw - 0.75), -0.26), 0.3, 0.34, tint=wood_tint(r, 0.74, 0.05))
        beam(m, (-L * 0.5, sy * (hw - 0.2), 0.07), (L * 0.5, sy * (hw - 0.2), 0.07), 0.2, 0.16, tint=wood_tint(r, 0.8, 0.05))
    # the rails: posts, a top rail and a mid rail, in lengths
    px = np.arange(-L * 0.5 + 0.3, L * 0.5 - 0.2, 2.2)
    px = np.append(px, L * 0.5 - 0.3)
    for sy in (-1, 1):
        y = sy * (hw - 0.2)
        for k, xx in enumerate(px):
            m.box((xx, y, rail * 0.5 + 0.02), (0.16, 0.16, rail + 0.04), "wood", tint=wood_tint(r, 0.78, 0.07), grain=True, ground=0.9)
            if k + 1 < len(px):
                x2 = px[k + 1]
                beam(m, (xx, y, rail - 0.06 + float(r.uniform(-0.02, 0.02))), (x2, y, rail - 0.06 + float(r.uniform(-0.02, 0.02))), 0.1, 0.12, tint=wood_tint(r, 0.84, 0.07))
                beam(m, (xx, y, rail * 0.5), (x2, y, rail * 0.5 + float(r.uniform(-0.02, 0.02))), 0.08, 0.1, tint=wood_tint(r, 0.8, 0.07))
        m.block((0.0, y, rail * 0.5), (L, 0.3, rail))
    # the trestles: two raked posts, a cap beam, cross braces, a sill
    for xb, dz in zip(bents, drop):
        cap = -0.43
        for sy in (-1, 1):
            beam(m, (xb, sy * (hw - 0.75), cap), (xb, sy * (hw - 0.75 + 0.07 * dz), cap - dz), 0.34, 0.34, tint=wood_tint(r, 0.7, 0.06), up=(1, 0, 0))
        beam(m, (xb, -hw + 0.3, cap - 0.17), (xb, hw - 0.3, cap - 0.17), 0.3, 0.34, tint=wood_tint(r, 0.72, 0.05), up=(1, 0, 0))
        z = cap - 0.8
        k = 0
        while z - 3.2 > cap - dz:
            w0 = hw - 0.75 + 0.07 * (cap - z)
            w1 = hw - 0.75 + 0.07 * (cap - z + 3.2)
            s = 1 if k % 2 else -1
            beam(m, (xb + 0.19, s * w0, z), (xb + 0.19, -s * w1, z - 3.2), 0.12, 0.2, tint=wood_tint(r, 0.76, 0.06), up=(1, 0, 0))
            beam(m, (xb - 0.19, -w1 - 0.2, z - 3.2), (xb - 0.19, w1 + 0.2, z - 3.2), 0.14, 0.22, tint=wood_tint(r, 0.74, 0.06), up=(1, 0, 0))
            z -= 3.2
            k += 1
    return m


def build_long_bridge():
    L = LONG_L
    n = int(round(L / 6.6))
    xs = [(-L * 0.5) + L * (k + 0.5) / n for k in range(n)]
    # (the gorge is deepest under the bridge's middle: the posts go down 15 m there, 5 m at the rims; what is in the rock is not seen)
    drop = [5.0 + 11.0 * math.sin(math.pi * (k + 0.5) / n) ** 0.8 for k in range(n)]
    return timber_bridge("SM_RD_LongBridge", L, LONG_W, 811, xs, drop)


def build_plank_bridge():
    L = PLANK_L
    return timber_bridge("SM_RD_PlankBridge", L, PLANK_W, 813, [-L * 0.5 + 1.2, -1.9, 1.9, L * 0.5 - 1.2], [2.2, 3.2, 3.2, 2.2], rail=0.95)


# ---- player two's harbour (phase 3): the concept's zig-zag pier, walked over the water, and the wharf at its end
# (perazim_plan.PIER1; Docs/UE59/PERAZIM.md, "Phase 3")
PIER_TOP = 0.10                                             # the pier's deck over DOCK_Z (the landing's and the wharf's ground)


def _planks(m, r, p0, u, L, W, top, a0=0.0, thick=0.07, skip=()):
    """Planks across a walk from p0 along u (unit, 2) for L metres, W wide, their tops at `top`."""
    yaw = math.degrees(math.atan2(u[1], u[0]))
    x = a0
    while x < L - 0.02:
        pw = min(float(r.choice([0.28, 0.32, 0.36, 0.42])), L - x)
        c = p0 + u * (x + pw * 0.5)
        m.box((c[0], c[1], top - thick * 0.5 + float(r.uniform(-0.005, 0.005))), (pw - 0.016, W + float(r.uniform(-0.08, 0.08)), thick), "wood", R=rot_z(yaw),
              tint=wood_tint(r, 0.9, 0.1), grain=True, ground=1.0, skip=skip)
        x += pw


def _pile(m, r, x, y, top, foot=-6.0, w=0.32, rope=False):
    m.box((x, y, (top + foot) * 0.5), (w, w, top - foot), "wood", R=rot_z(float(r.uniform(0, 25))), tint=wood_tint(r, 0.7, 0.08), grain=True, ground=0.75, top="wood_end")
    if rope:
        m.box((x, y, top - 0.2), (w + 0.05, w + 0.05, 0.07), "rope", ground=1.0, edges=False)


def build_zigpier():
    """The zig-zag pier: three legs of plank deck PIER_W wide on pile bents (two piles a bent, standing up past the
    deck as mooring posts, a cap beam and two stringers under it), a square landing over each corner, a kerb beam along
    each edge (no rail: the concept's has none, and a rail's posts would take the deck's edge cells from the grid).
    Origin: the pier's first point on the landing's edge, z 0 = DOCK_Z; +X east, +Y north (placed unturned).
    Collision = its faces: the deck is what a unit walks on over the sea."""
    import perazim_plan as P
    m = Mesh("SM_RD_ZigPier", seed=971)
    r = np.random.default_rng(971)
    pts = [np.array(p, np.float64) - np.array(P.PIER1["pts"][0]) for p in P.PIER1["pts"]]
    W, hw = P.PIER_W, P.PIER_W * 0.5
    for k, (p0, p1) in enumerate(zip(pts[:-1], pts[1:])):
        d = p1 - p0
        L = float(np.linalg.norm(d))
        u = d / L
        n = np.array([-u[1], u[0]])
        top = PIER_TOP + 0.012 * (k % 2)                    # (two legs never lie in one plane where they cross at a corner)
        _planks(m, r, p0, u, L, W - 0.3, top)
        for s in (-1, 1):
            a0, a1 = p0 + n * s * (hw - 0.8), p1 + n * s * (hw - 0.8)
            beam(m, (a0[0], a0[1], top - 0.22), (a1[0], a1[1], top - 0.22), 0.26, 0.3, tint=wood_tint(r, 0.66, 0.05))
            # (the kerb stops short of a corner's landing: nothing lies across the walk there)
            t0, t1 = ((W + 1.5) * 0.5 + 0.15 if k > 0 else 0.0), ((W + 1.5) * 0.5 + 0.15 if k + 2 < len(pts) else 0.0)
            a0, a1 = p0 + u * t0 + n * s * (hw - 0.1), p1 - u * t1 + n * s * (hw - 0.1)
            beam(m, (a0[0], a0[1], top + 0.03), (a1[0], a1[1], top + 0.03), 0.2, 0.2, tint=wood_tint(r, 0.78, 0.05))
        nb = max(2, int(round(L / 3.6)))
        for i in range(nb + 1):
            t = (i + (0.0 if 0 < i < nb else (0.35 if i == 0 else -0.35))) / nb
            c = p0 + d * min(max(t, 0.06), 0.94)
            if (k > 0 and i == 0) or (k + 2 < len(pts) and i == nb):
                continue                                     # (the corners have their own four piles)
            for s in (-1, 1):
                q = c + n * s * (hw + 0.14)
                _pile(m, r, q[0], q[1], top + float(r.uniform(0.5, 1.05)), rope=r.random() < 0.35)
            a0, a1 = c - n * (hw + 0.4), c + n * (hw + 0.4)
            beam(m, (a0[0], a0[1], top - 0.5), (a1[0], a1[1], top - 0.5), 0.26, 0.28, tint=wood_tint(r, 0.64, 0.05))
            if i % 2 == 0:                                   # (a cross brace under every other bent)
                beam(m, (a0[0], a0[1], top - 0.7), (a1[0], a1[1], top - 2.3), 0.12, 0.18, tint=wood_tint(r, 0.62, 0.05))
    # the corners: a square landing of planks a finger over both legs, a pile at each of its corners
    for k in range(1, len(pts) - 1):
        d0, d1 = pts[k] - pts[k - 1], pts[k + 1] - pts[k]
        b = d0 / np.linalg.norm(d0) + d1 / np.linalg.norm(d1)
        b = b / np.linalg.norm(b)
        nb_ = np.array([-b[1], b[0]])
        side = W + 1.5
        top = PIER_TOP + 0.03
        _planks(m, r, pts[k] - b * side * 0.5, b, side, side, top, thick=0.06)
        for (sa, sb) in ((-1, -1), (-1, 1), (1, -1), (1, 1)):
            q = pts[k] + b * sa * (side * 0.5 + 0.1) + nb_ * sb * (side * 0.5 + 0.1)
            _pile(m, r, q[0], q[1], top + float(r.uniform(0.7, 1.2)), rope=True)
        for sb in (-1, 1):
            a0, a1 = pts[k] - b * side * 0.5 + nb_ * sb * (side * 0.5 - 0.3), pts[k] + b * side * 0.5 + nb_ * sb * (side * 0.5 - 0.3)
            beam(m, (a0[0], a0[1], top - 0.3), (a1[0], a1[1], top - 0.3), 0.26, 0.3, tint=wood_tint(r, 0.64, 0.05))
    # the landing's sea wall (its east side, either side of the pier's root): piles and a fender beam
    rt = P.PIER1["root"]
    o = np.array(P.PIER1["pts"][0])
    xw = rt[2] + 0.2 - o[0]
    y = rt[1] + 0.5
    while y < rt[3]:
        if abs(y - o[1]) > hw + 1.2:
            _pile(m, r, xw, y - o[1], float(r.uniform(0.45, 1.0)), foot=-3.0, rope=r.random() < 0.3)
        y += float(r.uniform(2.1, 2.9))
    for (y0, y1) in ((rt[1], o[1] - hw - 0.6), (o[1] + hw + 0.6, rt[3])):
        beam(m, (xw - 0.04, y0 - o[1], -0.14), (xw - 0.04, y1 - o[1], -0.14), 0.2, 0.26, tint=wood_tint(r, 0.7, 0.05))
        beam(m, (xw - 0.06, y0 - o[1], -0.7), (xw - 0.06, y1 - o[1], -0.7), 0.16, 0.5, tint=wood_tint(r, 0.6, 0.05))
    return m


WHARF_FINGERS = (10.0 - 14.9, 10.0 + 14.9, 10.0 - 27.1)    # (where Tools/ue/dress_harbours.py may lay a finger pier: no pile there)
WHARF_ROOT = (4.0, 16.0)                                    # the stretch of the sea side that the T pier's root takes


def build_wharf():
    """The wharf at the pier's end: planks over the wharf's ground (a finger thick: units walk the ground under them,
    so the game's harbour, which is that ground, is as on any quay), and round it the timber that makes it a wharf and
    not a mole: sheet planking down into the water, piles standing up past the deck, a fender beam. In the harbour's
    frame (a along the wharf = +X, b out to sea = -Y), its origin the middle of the landward side, z 0 = DOCK_Z. No
    collision."""
    import perazim_plan as P
    m = Mesh("SM_RD_Wharf", seed=973)
    r = np.random.default_rng(973)
    A0, A1 = P.HP.PORT_A
    Bd = P.WHARF_B
    # (the planks lie across the wharf, but for the strip along its sea edge where the harbour's own boardwalk is laid)
    _planks(m, r, np.array([A0 - 0.12, -(Bd - 2.1) * 0.5 + 0.1]), np.array([1.0, 0.0]), A1 - A0 + 0.24, Bd - 2.1 + 0.3, 0.035, skip=("-z",))
    _planks(m, r, np.array([A0 - 0.12, -(Bd - 1.05)]), np.array([1.0, 0.0]), A1 - A0 + 0.24, 2.1 + 0.3, 0.03, skip=("-z",))
    join = (P.PIER1["pts"][-1][1] - P.PIER1["origin"][1]) * P.PIER1["flip"]        # (a of the pier's end on the landward side)
    sides = (((A0, 0.0), (A1, 0.0), (0.0, 1.0), lambda a: abs(a - join) < P.PIER_W * 0.5 + 0.9),                # landward (mesh +Y is landward)
             ((A0, -Bd), (A1, -Bd), (0.0, -1.0), lambda a: WHARF_ROOT[0] - 0.5 < a < WHARF_ROOT[1] + 0.5 or any(abs(a - f) < 3.2 for f in WHARF_FINGERS)),
             ((A0, 0.0), (A0, -Bd), (-1.0, 0.0), lambda a: False), ((A1, 0.0), (A1, -Bd), (1.0, 0.0), lambda a: False))
    for (p0, p1, nrm, skip) in sides:
        p0, p1, nrm = np.array(p0), np.array(p1), np.array(nrm)
        L = float(np.linalg.norm(p1 - p0))
        u = (p1 - p0) / L
        # sheet planking in three courses, a hand outside the ground's own face
        for (z0, z1, t) in ((-0.62, 0.02, 0.74), (-1.25, -0.62, 0.66), (-2.4, -1.25, 0.58)):
            x = -0.1
            while x < L + 0.1:
                seg = min(float(r.uniform(2.4, 4.2)), L + 0.1 - x)
                a, b = p0 + u * x + nrm * 0.09, p0 + u * (x + seg) + nrm * 0.09
                beam(m, (a[0], a[1], (z0 + z1) * 0.5), (b[0], b[1], (z0 + z1) * 0.5), 0.1, z1 - z0 - 0.012, tint=wood_tint(r, t, 0.07), ground=0.9)
                x += seg
        a, b = p0 + nrm * 0.2 - u * 0.2, p1 + nrm * 0.2 + u * 0.2
        beam(m, (a[0], a[1], -0.2), (b[0], b[1], -0.2), 0.18, 0.24, tint=wood_tint(r, 0.74, 0.05))
        x = 0.5
        while x < L:
            along = (p0 + u * x)[0] if abs(u[0]) > 0.5 else None
            if along is None or not skip(along):
                q = p0 + u * x + nrm * 0.3
                _pile(m, r, q[0], q[1], float(r.uniform(0.3, 0.95)), rope=r.random() < 0.3)
            x += float(r.uniform(2.1, 2.9))
    for (a, b) in ((A0, 0.0), (A1, 0.0), (A0, -Bd), (A1, -Bd)):                    # (a stout pile at each corner)
        _pile(m, r, a + (0.3 if a > 0 else -0.3), b + (0.3 if b == 0.0 else -0.3), float(r.uniform(0.9, 1.2)), w=0.4, rope=True)
    return m


def gold_heap(m, c, rx, ry, h, n, rng, size=(0.13, 0.26), share=1.0, inner=None):
    """A heap of GOLD ORE (the owner, 11 Dec 2026: "this cart should have gold, not stone"): rdassets.ore_heap's way of
    piling (a stepped core, every lump dropped onto what lies under it, 2 cm into it: nothing floats). The core and the
    lumps are chunky nuggets of the `gold` slot (MI_RD_gold, build_perazim.EXTRA: warm metallic yellow), the biggest on
    top. (The owner again, the same day: "the cart should have more gold ... it still has some other little rocks in
    there. Please remove that": no host rock any more, share 1, and a full heaped load.) inner: (x, y) half sizes a
    lump's whole footprint stays within (a cart's side boards: nothing clips through them)."""
    c = np.asarray(c, np.float64)
    g = 0.05
    nx, ny = int(math.ceil(2 * rx / g)) + 9, int(math.ceil(2 * ry / g)) + 9
    hm = np.zeros((ny, nx))
    gx = (np.arange(nx) + 0.5) * g - nx * g * 0.5
    gy = (np.arange(ny) + 0.5) * g - ny * g * 0.5
    cell = 0.125
    kx, ky = max(1, int(round(1.6 * rx / cell))), max(1, int(round(1.6 * ry / cell)))
    kz = max(1, int(round(0.7 * h / cell)))
    u = ((np.arange(kx) + 0.5) * cell - kx * cell * 0.5) / (0.8 * rx)
    v = ((np.arange(ky) + 0.5) * cell - ky * cell * 0.5) / (0.8 * ry)
    col = np.floor(np.clip(1.0 - (u[:, None] ** 2 + v[None, :] ** 2), 0.0, 1.0) * kz + 0.5).astype(int)
    occ = np.arange(kz)[None, None, :] < col[..., None]
    if occ.any():
        m.lump(occ, (cell, cell, cell), (-kx * cell * 0.5, -ky * cell * 0.5, -0.02), "gold", pos=c, tint=(0.86, 0.8, 0.62), ground=1.0)
        cu = np.clip(((gx[None, :] + kx * cell * 0.5) / cell).astype(int), 0, kx - 1)
        cv = np.clip(((gy[:, None] + ky * cell * 0.5) / cell).astype(int), 0, ky - 1)
        inside = (np.abs(gx[None, :]) < kx * cell * 0.5) & (np.abs(gy[:, None]) < ky * cell * 0.5)
        hm = np.where(inside, col[cu, cv] * cell - 0.02, hm)
    for k in range(n):
        a, r = rng.uniform(0, 2 * math.pi), math.sqrt(rng.random())
        x, y = math.cos(a) * r * rx, math.sin(a) * r * ry
        gold = rng.random() < share
        s = rng.uniform(size[0], size[1], 3) * (1.0 - 0.3 * r) * (1.0 if gold else 0.9)
        if inner is not None:
            foot = 0.72 * max(s[0], s[1]) + 0.01                     # (its footprint's half diagonal, at any turn)
            if abs(x) + foot > inner[0] or abs(y) + foot > inner[1]:
                continue
        Rm = K.rot_z(rng.uniform(0, 90)) @ K.rot_x(rng.uniform(-10, 10)) @ K.rot_y(rng.uniform(-10, 10))
        q = 0.35 * min(s[0], s[1])
        i0, i1 = np.searchsorted(gx, x - q), np.searchsorted(gx, x + q) + 1
        j0, j1 = np.searchsorted(gy, y - q), np.searchsorted(gy, y + q) + 1
        base = float(hm[j0:j1, i0:i1].max()) if j1 > j0 and i1 > i0 else 0.0
        if base > h * (1.0 - r * r) + 0.03:
            continue
        z = base + s[2] * 0.5 - 0.035
        hm[j0:j1, i0:i1] = np.maximum(hm[j0:j1, i0:i1], z + s[2] * 0.5 - 0.03)
        if gold:
            w = float(rng.uniform(0.82, 1.12))
            m.box(c + (x, y, z), s, "gold", R=Rm, tint=(w, w * float(rng.uniform(0.9, 1.0)), w * float(rng.uniform(0.75, 1.0))), ground=1.0)
        else:
            m.box(c + (x, y, z), s, "stone", R=Rm, tint=A.stone_tint(rng, 0.56, 0.1), ground=0.95)


def build_gold_cart():
    """SM_RD_GoldCart: the kit's ore cart (rdassets.build_cart, SM_RD_Cart: other maps keep that one, heaped with pale
    stone) with its load taken out and a heap of gold ore in its place. The same bed, wheels and draw bar; the heap
    rests on the bed's planks (their top 0.55, the heap from 0.57: a tilted lump's corner stays in the planks) inside the side boards."""
    src = A.get("SM_RD_Cart")
    m = Mesh("SM_RD_GoldCart", seed=251)
    for slot, quads in src.q.items():
        if slot != "ore":
            m.q.setdefault(slot, []).extend(quads)
    for k in ("lamps", "flames", "blockers"):
        if hasattr(src, k):
            setattr(m, k, list(getattr(src, k)))
    # (a full load heaped well over the rim (the boards' tops are at 0.93 m): the mound 0.68 m over the bed, 160 lumps
    # tried, every one inside the boards' inner faces, x 0.905 and y 0.48)
    gold_heap(m, (0.0, 0.0, 0.57), 0.84, 0.44, 0.68, 160, m.rng, inner=(0.89, 0.465))
    return m


def build_gold_ore(v=0):
    """SM_RD_GoldOre_A / _B: a loose pile of gold ore on the ground by a portal (a low mound; its foot 2 cm in the ground)."""
    m = Mesh("SM_RD_GoldOre_%s" % "AB"[v], seed=253 + v)
    rx, ry, h = ((0.8, 0.6, 0.42), (0.55, 0.5, 0.3))[v]
    gold_heap(m, (0.0, 0.0, 0.0), rx, ry, h, (70, 44)[v], m.rng)
    return m


KINDS = {"SM_RD_PlankBridge": (build_plank_bridge, "complex"), "SM_RD_ZigPier": (build_zigpier, "complex"), "SM_RD_Wharf": (build_wharf, "none"),
         "SM_RD_GoldCart": (build_gold_cart, "boxes"), "SM_RD_GoldOre_A": (lambda: build_gold_ore(0), "boxes"), "SM_RD_GoldOre_B": (lambda: build_gold_ore(1), "boxes")}
# (phase 3: SM_RD_LongBridge is pzassets_peaks.py's, the trestle bridge on stone piers; build_long_bridge above is phase 1's first build, kept for reference)
PROPS = sorted(KINDS)
A.KINDS.update(KINDS)                                       # (rdassets.get() knows them too)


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
            cam = RP.camera(c + np.array([-0.55, -1.2, 0.45]) * size * 0.8, c, 40.0, (960, 540))
            RP.render([m], cam, os.path.join(out, "pz_%s.png" % n), sun=(0.6, -0.5, 0.62))
        print("previews in", out)


if __name__ == "__main__":
    main(sys.argv[1:])
