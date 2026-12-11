#!/usr/bin/env python3
"""Baal-Perazim, the COAST region's own props, built with the redesign's kit (rdkit, rdassets' helpers):
SourceArt/Redesign/Meshes/SM_RD_*.glb. Owned by the `coast` agent (Docs/UE59/PERAZIM.md, "Coast: status").

    Tools/.venv/Scripts/python.exe Tools/redesign/pzassets_coast.py [name ...] [--preview]

  SM_RD_Blossom_A..C_Trunk / _Leaves   cherry-blossom trees (the concept's pink trees): a gnarled trunk that leans
                       and forks low into wide boughs, a broad airy crown of blossom heaps from pink to near white. Two
                       meshes a tree, as the redesign's pines: the forest's builder (build_perazim.py, forest_step) takes
                       any *_Trunk kind of the scatter with its *_Leaves from /Game/Redesign/Meshes. B 5 m, A 6.5 m, C 8 m
                       tall. To the detail of the game's broadleaf trees (owner, 11 Dec 2026; Tools/redesign/rdtrees.py):
                       12.5 cm bark voxels (MI_RD_cherrybark), 25 cm blossom cubes each shaded by the sky it sees
                       (MI_RD_blossom: T_RD_blossom's petals, pink and white, a little green), lace at the rims.
  SM_RD_SeaRock_A..C   the shore's rocks (1.6 to 3.6 m), of the cliffs' warm stone, little moss
  SM_RD_CragLintel     the rock face over the portal of a mine cut into a crag (mines 4 and 5)
  SM_RD_PierWalk       the harbours' timber: a zig-zag plank boardwalk laid over the quay from its landward corner to
                       the pier's root (the concept's zig-zag pier), mooring posts at its corners, and a row of piles
                       with a fender beam along the quay's sea wall. In the harbour's own frame (highcliff_plan.port:
                       a along the quay = +X, b out to sea = -Y), its origin the middle of the quay's landward side, z 0
                       the quay's top (DOCK_Z). No collision: units walk the quay's ground under the planks (9 cm).
"""
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rdkit as K  # noqa: E402
import rdassets as A  # noqa: E402
from rdkit import Mesh, rot_z  # noqa: E402
from rdassets import beam, wood_tint, leaf_cluster, chipped, stone_tint  # noqa: E402

PINKS = [K.hexc(c) for c in ("#f29ac0", "#f7b4d0", "#e87fae", "#fbd0e0", "#ee8fb8")]
BARK = np.array([0.6, 0.5, 0.5])
# the boardwalk's corners in the harbour's frame (a along the quay, b out to sea): from the quay's landward corner in a
# Z to the pier's root (highcliff_plan.port: the pier stands at a 10, b 16)
WALK = [(-26.0, 2.0), (-4.0, 4.2), (-10.5, 10.8), (7.6, 12.6), (10.0, 16.2)]
WALK_W = 3.4
# where Tools/ue/dress_harbours.py may lay a finger pier (14.9 and 27.1 m either side of the T pier): no pile there either
FINGERS = (10.0 - 14.9, 10.0 + 14.9, 10.0 - 27.1)
PIER_A = (4.0, 16.0)                               # the stretch of the quay's wall the pier's root takes: no piles there


def build_blossom(v=0, part="both"):
    """A cherry in blossom, to the detail of the game's broadleaf trees (owner, 11 Dec 2026; rdtrees.py): a trunk of
    12.5 cm voxels in bark plates that twist as it climbs, leaning, with stepped roots and moss on one side, forking
    low into wide boughs that run out and climb, each forking again into thinner limbs and twigs; over them a broad,
    flat-bottomed, airy crown of blossom heaps (pads with smaller ones stacked on top, rims stepping out and down,
    little clusters hanging), holes and a lacy rim, each 25 cm cube shaded by the sky it sees, each heap its own
    pink or near white. Heights, spread, pivot and the trunk's blocker as before."""
    import rdtrees as RT
    name = "SM_RD_Blossom_%s" % "ABC"[v] + {"trunk": "_Trunk", "leaves": "_Leaves", "both": ""}[part]
    m = Mesh(name, seed=940 + v)
    r = np.random.default_rng(940 + v)
    H = (6.5, 5.0, 8.0)[v]
    R0 = (3.3, 2.5, 4.2)[v]
    girth = (0.55, 0.45, 0.68)[v]
    trunk, leaves = part in ("trunk", "both"), part in ("leaves", "both")
    lean = np.array([r.uniform(-0.22, 0.22), r.uniform(-0.22, 0.22), 1.0])
    fork = H * 0.36
    p = np.array([0.0, 0.0, -0.35])
    path = [p.copy()]
    for k in range(3):                                           # the trunk: three lengths that wander
        p = p + lean / lean[2] * ((fork + 0.35) / 3.0) + np.array([r.uniform(-0.1, 0.1), r.uniform(-0.1, 0.1), 0])
        path.append(p.copy())
    nb = (4, 3, 5)[v]
    base = r.uniform(0, 360)
    ends, wood = [], []
    for b in range(nb):                                          # the boughs: wide, rising, each forks once (the same draws whichever part)
        an = base + b * 360.0 / nb + r.uniform(-22, 22)
        up = r.uniform(26, 46)
        L = R0 * r.uniform(0.52, 0.7)
        d = np.array([math.cos(math.radians(an)) * math.cos(math.radians(up)), math.sin(math.radians(an)) * math.cos(math.radians(up)), math.sin(math.radians(up))])
        q = p + d * L
        wood.append((p - d * 0.1, q, girth * 0.62, girth * 0.4, 1.3, 1, 0.18))
        for f in (-1, 1):
            an2 = an + f * r.uniform(20, 42)
            up2 = min(70, up + r.uniform(4, 22))
            L2 = R0 * r.uniform(0.3, 0.44)
            d2 = np.array([math.cos(math.radians(an2)) * math.cos(math.radians(up2)), math.sin(math.radians(an2)) * math.cos(math.radians(up2)), math.sin(math.radians(up2))])
            e = q + d2 * L2
            wood.append((q, e, girth * 0.36, 0.125, 1.2, 1, 0.12))
            for t in range(2):                                   # twigs into the crown
                a3 = math.radians(an2 + r.uniform(-60, 60))
                wood.append((e, e + np.array([math.cos(a3) * 0.7, math.sin(a3) * 0.7, r.uniform(0.2, 0.6)]), 0.125, 0.125, 1.0, 1, 0.0))
            ends.append(e)
        ends.append(q + np.array([0, 0, 0.5]))
    ends.append(p + np.array([0, 0, H - fork - 0.9]))             # the crown's top
    if trunk:
        W = RT.Wood((-R0 - 1.5, -R0 - 1.5, -0.35), (R0 + 1.5, R0 + 1.5, H + 0.5), 960 + v, RT.BLOSSOM_BARK)
        W.column(path, girth * 0.6, girth * 0.46, flare=(0.8, 0.45, 0.22), twist=0.14, top=p[2] + 0.25)
        W.roots(path[0][:2], girth * 0.6, n=4, steps=(0.375, 0.25, 0.125), w=0.25 if girth < 0.6 else 0.375, step=0.28)
        for (a, b, t0, t1, climb, step, wob) in wood:
            W.limb(a, b, t0, t1, climb=climb, step=step, wobble=wob)
        W.moss(top=1.2, amount=0.3)
        RT.mesh_grid(m, W.g, "cherrybark", edges=True, face=RT.bark_faces())
        m.block((0, 0, 1.0), (girth * 1.1, girth * 1.1, 2.0))
    if leaves:
        C = RT.Crown((-R0 - 2.6, -R0 - 2.6, fork - 0.6), (R0 + 2.6, R0 + 2.6, H + 1.4), 950 + v)
        k = (R0 / 3.3) ** 0.6
        for i, e in enumerate(ends):
            c = e + np.array([r.uniform(-0.3, 0.3), r.uniform(-0.3, 0.3), r.uniform(0.0, 0.3)])
            rx = r.uniform(1.2, 1.7) * k
            rz = r.uniform(0.6, 0.85)
            hue = RT.BLOSSOM_HUES[int(r.integers(0, len(RT.BLOSSOM_HUES)))]
            tone = r.uniform(-0.04, 0.05)
            C.pad(c, (rx, rx * r.uniform(0.8, 1.2), rz), p=r.uniform(2.6, 3.4), pz=2.4, flat=0.5, tone=tone, hue=hue)
            for _ in range(int(r.integers(2, 4))):               # heaps stacked on top, paler
                a = r.uniform(0, 2 * math.pi)
                f = r.uniform(0.0, 0.55)
                rr = rx * r.uniform(0.42, 0.66)
                C.pad(c + (math.cos(a) * rx * f, math.sin(a) * rx * f, rz * 0.75 + r.uniform(0.1, 0.3)), (rr, rr * r.uniform(0.8, 1.25), r.uniform(0.3, 0.45)), p=r.uniform(2.8, 3.8),
                      pz=3.0, tone=tone + r.uniform(0.03, 0.08), hue=RT.BLOSSOM_HUES[0] if r.random() < 0.5 else hue)
            for _ in range(int(r.integers(2, 5))):               # stepping out and down from the rim
                a = r.uniform(0, 2 * math.pi)
                rr = rx * r.uniform(0.3, 0.48)
                C.pad(c + (math.cos(a) * rx * 0.95, math.sin(a) * rx * 0.95, rz * r.uniform(-0.8, 0.2)), (rr, rr * r.uniform(0.8, 1.25), r.uniform(0.25, 0.4)), p=r.uniform(2.6, 3.6),
                      pz=2.8, tone=tone - 0.03, hue=hue)
            for _ in range(int(r.integers(0, 2))):               # little clusters hanging under
                a = r.uniform(0, 2 * math.pi)
                C.pad(c + (math.cos(a) * rx * 0.75, math.sin(a) * rx * 0.75, -rz - r.uniform(0.0, 0.3)), (r.uniform(0.3, 0.45),) * 2 + (r.uniform(0.3, 0.45),), p=2.6, pz=2.4,
                      tone=tone - 0.06, hue=hue)
        C.solidify(noise=0.42, scale=3.0, floor=fork + 0.55)                  # (the crown's underside stays where it was: head room)
        C.ragged(top=0.07, side=0.09, under=0.24, edge=0.36, strays=0.05, hang=0.06, floor=fork + 0.55)
        C.shade(RT.BLOSSOM_RAMP, jitter=0.24)
        RT.mesh_grid(m, C.lace(share=0.3, keep=0.66, tabs=0.07), "blossom", face=RT.leaf_faces())
    return m


def build_pierwalk():
    m = Mesh("SM_RD_PierWalk", seed=960)
    r = np.random.default_rng(960)
    P = [np.array([a, -b]) for (a, b) in WALK]                    # (the harbour's b is the mesh's -Y)
    hw = WALK_W * 0.5
    top = 0.09
    for (p0, p1) in zip(P[:-1], P[1:]):
        d = p1 - p0
        L = float(np.linalg.norm(d))
        u = d / L
        n = np.array([-u[1], u[0]])
        yaw = math.degrees(math.atan2(u[1], u[0]))
        # two bearers on the quay, the planks across them (each its own width, tint and a finger's lift), a kerb each side
        for s in (-1, 1):
            a0, a1 = p0 + n * s * (hw - 0.5), p1 + n * s * (hw - 0.5)
            beam(m, (a0[0], a0[1], 0.02), (a1[0], a1[1], 0.02), 0.22, 0.05, tint=wood_tint(r, 0.7, 0.05), ground=0.85)
        x = -0.6
        while x < L + 0.6 - 0.02:
            pw = min(float(r.choice([0.28, 0.32, 0.36, 0.42])), L + 0.6 - x)
            c = p0 + u * (x + pw * 0.5)
            m.box((c[0], c[1], top - 0.025 + float(r.uniform(-0.005, 0.005))), (pw - 0.016, WALK_W + float(r.uniform(-0.1, 0.1)), 0.05), "wood", R=rot_z(yaw),
                  tint=wood_tint(r, 0.9, 0.1), grain=True, ground=1.0, skip=("-z",))
            x += pw
        for s in (-1, 1):
            a0, a1 = p0 + n * s * (hw - 0.12), p1 + n * s * (hw - 0.12)
            beam(m, (a0[0], a0[1], top + 0.05), (a1[0], a1[1], top + 0.05), 0.14, 0.1, tint=wood_tint(r, 0.8, 0.05))
    # a mooring post outside each corner, on both sides of the walk
    for k, p in enumerate(P):
        d0 = (P[k] - P[k - 1]) if k > 0 else (P[1] - P[0])
        d1 = (P[k + 1] - P[k]) if k + 1 < len(P) else d0
        b = d0 / np.linalg.norm(d0) + d1 / np.linalg.norm(d1)
        b = b / max(np.linalg.norm(b), 1e-6)
        n = np.array([-b[1], b[0]])
        for s in (-1, 1):
            c = p + n * s * (hw + 0.45)
            hgt = float(r.uniform(0.95, 1.3))
            m.box((c[0], c[1], hgt * 0.5 - 0.05), (0.26, 0.26, hgt + 0.1), "wood", R=rot_z(float(r.uniform(0, 30))), tint=wood_tint(r, 0.74, 0.07), grain=True, ground=0.8,
                  top="wood_end")
            m.box((c[0], c[1], hgt - 0.22), (0.3, 0.3, 0.07), "rope", ground=1.0, edges=False)
    # the quay's sea wall: piles, a fender beam between them (not where the pier's root is)
    b = 16.0 + 0.24
    piles = []
    a = -28.0 + 0.6
    while a < 24.0:
        if not (PIER_A[0] < a < PIER_A[1]) and all(abs(a - f) > 3.2 for f in FINGERS):
            piles.append(a)
        a += float(r.uniform(2.2, 3.0))
    for a in piles:
        hgt = float(r.uniform(0.55, 1.05))
        m.box((a, -b, (hgt - 3.4) * 0.5), (0.34, 0.34, hgt + 3.4), "wood", tint=wood_tint(r, 0.68, 0.07), grain=True, ground=0.7, top="wood_end")
    for (a0, a1) in ((-28.0, PIER_A[0]), (PIER_A[1], 24.0)):
        beam(m, (a0, -b + 0.02, -0.12), (a1, -b + 0.02, -0.12), 0.2, 0.26, tint=wood_tint(r, 0.72, 0.05))
        beam(m, (a0, -b + 0.02, -0.95), (a1, -b + 0.02, -0.95), 0.16, 0.2, tint=wood_tint(r, 0.62, 0.05))
    # a stack of crab pots and a coil by the walk's first corner: the harbour is worked
    c = P[1] + np.array([2.6, 1.4])
    for k in range(3):
        m.box((c[0] + 0.5 * (k % 2), c[1] + 0.2 * k, 0.22 + 0.42 * (k // 2)), (0.6, 0.45, 0.4), "wood", R=rot_z(float(r.uniform(-12, 12))), tint=wood_tint(r, 0.82, 0.08),
              grain=True, ground=0.85)
    return m


def build_searock(v=0):
    """A rock of the shore (1.6 to 3.6 m): two to five turned, chipped blocks of the cliffs' own warm stone grown
    together, the biggest in the middle, little moss (the salt keeps it off): the concept's boulder bands between the
    grass and the sand. The redesign's SM_RD_Boulder is a meadow's stone, green with moss: on a beach it read as a
    green cube."""
    m = Mesh("SM_RD_SeaRock_%s" % "ABC"[v], seed=980 + v)
    r = m.rng
    n = (2, 3, 5)[v]
    big = (1.7, 2.3, 2.9)[v]
    for i in range(n):
        f = 1.0 if i == 0 else float(r.uniform(0.45, 0.75))
        sz = np.array([r.uniform(0.85, 1.2), r.uniform(0.7, 1.0), r.uniform(0.6, 0.95)]) * big * f
        a = r.uniform(0, 2 * math.pi)
        d = 0.0 if i == 0 else big * float(r.uniform(0.45, 0.75))
        R = rot_z(r.uniform(0, 180)) @ K.rot_x(r.uniform(-9, 9)) @ K.rot_y(r.uniform(-9, 9))
        chipped(m, (math.cos(a) * d, math.sin(a) * d, sz[2] * 0.36), sz, "stone", R=R, tint=stone_tint(r, 0.74, 0.07, 0.06), moss=float(r.uniform(0.02, 0.22)), chips=5, rng=r,
                cell=0.25, ground=0.8)
    lo, hi = m.bounds()
    m.block(((lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5, 0.8), ((hi[0] - lo[0]) * 0.8, (hi[1] - lo[1]) * 0.8, 1.6))
    return m


LINTEL = (4.7, 3.2, 10.85)                          # the rock over a crag's portal: its width, from and to (m over the mine's floor)


def build_craglintel():
    """The rock face over the portal of a mine cut into a crag (perazim_coast.CRAGS): columns of rough blocks from the
    portal's head to the crag's top, each standing out by its own hand or two, as the bake's rock facing beside it. In
    the mine's frame (X across the portal, Y into the hill), its origin the threshold on the floor. The props' stone
    (MI_PZ_stone) is paler than the cliffs' rock (MI_PZ_rock): the tint brings it down to the rock's."""
    m = Mesh("SM_RD_CragLintel", seed=990)
    r = m.rng
    W, z0, z1 = LINTEL
    x = -W * 0.5
    while x < W * 0.5 - 0.05:
        cw = min(float(r.choice([0.625, 0.75, 0.875, 1.0, 1.25])), W * 0.5 - x)
        if W * 0.5 - (x + cw) < 0.4:
            cw = W * 0.5 - x
        out = float(r.choice([0.04, 0.1, 0.18, 0.28, 0.4]))
        tint0 = stone_tint(r, 0.84, 0.08, 0.035)        # (phase 3: the cliffs' own rock, MI_PZ_rock; build_perazim.py gives the lintel that material)
        z = z0
        while z < z1 - 1e-6:
            bh = float(r.choice([0.75, 1.0, 1.25, 1.5, 2.0]))
            if z1 - (z + bh) < 0.6:
                bh = z1 - z
            top = z + bh >= z1 - 1e-6
            o = out + float(r.uniform(-0.05, 0.05))
            moss = float(np.clip(0.5 + (0.4 if top else 0.0) + r.uniform(-0.25, 0.3), 0, 1))
            chipped(m, (x + cw * 0.5, 0.35 - o * 0.5, z + bh * 0.5), (cw - 0.02, 1.1 + o, bh - 0.015), "stone", tint=tint0 * float(r.uniform(0.95, 1.04)), moss=moss,
                    chips=int(r.choice([0, 1, 1, 2])), rng=r, cell=0.25 if cw > 0.9 else 0.125, ground=1.0)
            z += bh
        x += cw
    return m


KINDS = {"SM_RD_PierWalk": (build_pierwalk, "none"), "SM_RD_CragLintel": (build_craglintel, "none")}
for _v in range(3):
    KINDS["SM_RD_SeaRock_%s" % "ABC"[_v]] = (lambda v=_v: build_searock(v), "boxes")
for _v in range(3):
    KINDS["SM_RD_Blossom_%s_Trunk" % "ABC"[_v]] = (lambda v=_v: build_blossom(v, "trunk"), "complex")      # (a trunk stops a unit, as the game's trees')
    KINDS["SM_RD_Blossom_%s_Leaves" % "ABC"[_v]] = (lambda v=_v: build_blossom(v, "leaves"), "none")
A.KINDS.update(KINDS)                                       # (rdassets.get() knows them too)
PROPS = sorted(KINDS)                                       # (what build_perazim.py's props step must import: "Coast: status")


def main(argv):
    names = [a for a in argv if not a.startswith("--")] or sorted(KINDS)
    total = 0
    for n in names:
        m = A.get(n)
        meta = m.export(collision=KINDS[n][1])
        total += meta["quads"]
        lo, hi = meta["bounds"]
        print("%-28s %6d quads  %.2f x %.2f x %.2f m%s" % (n, meta["quads"], hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], "  %d blockers" % meta["blockers"] if meta.get("blockers") else ""))
    print("%d meshes, %d quads" % (len(names), total))
    if "--preview" in argv:
        import rdpreview as RP
        out = os.path.join(K.OUT, "Previews")
        os.makedirs(out, exist_ok=True)
        todo = [("pz_Blossom", [("SM_RD_Blossom_%s_Trunk" % c, "SM_RD_Blossom_%s_Leaves" % c) for c in "BAC"]), ("pz_PierWalk", [("SM_RD_PierWalk",)]),
                ("pz_SeaRock", [("SM_RD_SeaRock_%s" % c,) for c in "ABC"] + [("SM_RD_CragLintel",)])]
        for fname, groups in todo:
            ms = []
            x = 0.0
            for g in groups:
                for n in g:
                    mm = Mesh(n)
                    mm.add(A.get(n), (x, 0, 0))
                    ms.append(mm)
                x += 9.0
            lo = np.min([mm.bounds()[0] for mm in ms], axis=0)
            hi = np.max([mm.bounds()[1] for mm in ms], axis=0)
            c = (lo + hi) * 0.5
            size = float(np.max(hi - lo))
            cam = RP.camera(c + np.array([-0.35, -1.2, 0.75]) * size * 0.8, c, 40.0, (1280, 720))
            RP.render(ms, cam, os.path.join(out, fname + ".png"), sun=(0.6, -0.5, 0.62))
        print("previews in", out)


if __name__ == "__main__":
    main(sys.argv[1:])
