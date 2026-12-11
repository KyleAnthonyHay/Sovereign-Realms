#!/usr/bin/env python3
"""Baal-Perazim's own props, built with the redesign's kit (rdkit, rdassets' helpers): SourceArt/Redesign/Meshes/SM_RD_*.glb.

    Tools/.venv/Scripts/python.exe Tools/redesign/pzassets.py [name ...] [--preview]

  SM_RD_LongBridge     the long timber bridge over the gorge (perazim_shared.LONG_BRIDGE: 52.5 m): a plank deck on two
                       stringers, trestle bents with braces standing down into the gorge, post-and-rail sides
  SM_RD_PlankBridge    a plank bridge over the river (12.5 m; scaled a little along its length to each crossing)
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


KINDS = {"SM_RD_LongBridge": (build_long_bridge, "complex"), "SM_RD_PlankBridge": (build_plank_bridge, "complex")}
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
