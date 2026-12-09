#!/usr/bin/env python3
"""The Catapult Tower's engine: the redesign's catapult (Tools/units/catapult_art.py) standing on a tower's deck.

    Tools/.venv/Scripts/python.exe -I Tools/units/catapult_tower_engine.py [--art <checkout with Tools/redesign and SourceArt>] [--out <folder>]

It is the same machine and the same crewman, without its wheels: where they were it stands on a timber bed, which is
all this script makes (the rest is DA_Catapult's, taken over by Tools/ue/import_catapult_tower.py):

  SM_CatTower_Bed   two heavy sleepers under the sills (they box in the axles), shod in iron, on a low turntable of
                    planks with an iron pin: the engine turns on it to its mark. Origin: the middle of the machine's
                    footprint on the deck. Art axes as the catapult's: metres, +X its left, +Y its back, +Z up.
"""
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ARGS = sys.argv[1:]


def arg(name, default):
    return ARGS[ARGS.index(name) + 1] if name in ARGS else default


ART = os.path.abspath(arg("--art", os.path.join(HERE, "..", "..")))
sys.path.insert(0, os.path.join(ART, "Tools", "redesign"))
from rdkit import Mesh, rot_z  # noqa: E402

OUT = arg("--out", os.path.join(ART, "SourceArt", "Units", "CatapultTower"))
IRON = (0.60, 0.59, 0.60)
BOLT = (1.05, 1.03, 1.0)
SLEEPER_Y, SLEEPER_TOP = 0.85, 0.50          # the catapult's axles (WHEEL_Y) and the underside of its sills


def wt(r, base=0.9, var=0.08):
    b = base * (1.0 + r.uniform(-var, var))
    return np.clip(np.array([b * 1.02, b, b * 0.96]), 0, 1)


def build_bed():
    m = Mesh("SM_CatTower_Bed", seed=931)
    r = m.rng
    # the turntable: a low eight-sided table of planks, an iron ring round it, the pin in its middle
    for k, a in enumerate((0, 45, 90, 135)):
        m.box((0, 0, 0.07), (2.30 - 0.004 * k, 2.30 * 0.4142, 0.14 - 0.002 * k), "plank", R=rot_z(a), tint=wt(r, 0.82 - 0.03 * (k % 2)), grain=True, ground=0.9)
        m.box((0, 0, 0.035), (2.38 - 0.004 * k, 2.38 * 0.4142, 0.07), "metal", R=rot_z(a + 22.5), tint=IRON, ground=1.0)
    m.box((0, 0, 0.18), (0.34, 0.34, 0.10), "metal", tint=IRON, ground=1.0)
    m.box((0, 0, 0.25), (0.16, 0.16, 0.06), "metal", tint=BOLT, ground=1.0, edges=False)
    # the sleepers under the sills, where the axles were
    for sy in (-1, 1):
        y = sy * SLEEPER_Y
        m.box((0, y, 0.14 + (SLEEPER_TOP - 0.14) * 0.5), (2.20, 0.36, SLEEPER_TOP - 0.14), "wood_dark", tint=wt(r, 0.74), grain=True, ground=0.92)
        for sx in (-1, 1):
            m.box((sx * 1.103, y, 0.32), (0.012, 0.32, 0.30), "wood_end", tint=wt(r, 0.8), ground=1.0, edges=False)
            m.box((sx * 0.98, y, 0.32), (0.10, 0.40, 0.40), "metal", tint=IRON, ground=1.0)                 # an iron strap round each end
            for (dy, dz) in ((-0.11, 0.10), (0.11, 0.10), (-0.11, -0.10), (0.11, -0.10)):
                m.box((sx * 0.98, y + sy * 0.203, 0.32 + dz), (0.05, 0.03, 0.05), "metal", tint=BOLT, ground=1.0, edges=False) if dy * sy > 0 else None
    # two short blocks between the sleepers, under the base's cross beams
    for sx in (-1, 1):
        m.box((sx * 0.58, 0, 0.31), (0.26, 1.30, 0.34), "wood", tint=wt(r, 0.84), grain=True, ground=0.92)
    return m


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    meta = build_bed().export(OUT, extra=dict(part="Bed", pivot=[0.0, 0.0, 0.0]))
    print("SM_CatTower_Bed: %d quads -> %s" % (meta["quads"], OUT))
