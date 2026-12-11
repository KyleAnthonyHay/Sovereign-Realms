#!/usr/bin/env python3
"""Highcliff Reach, everything the editor bakes: the redesign's ground, cliffs, dressing, trees, layout, water and scenery,
from the plan (Tools/redesign/highcliff_plan.py).

    Tools/.venv/Scripts/python.exe Tools/redesign/highcliff_bake.py [--no-scenery] [--no-ground] [--quick]

    --no-scenery  keep Saved/Highcliff's scenery quads (the ring, the far lands and the mountains take minutes)
    --plants-only the plan, the masks (the flowers' cover) and Saved/Highcliff/scatter.* only: no mesh is baked again
                  (with --no-scenery: what a change of the dressing's plants needs; then STEPS=['materials','forest'])
    --no-slopes   no plants on the stepped slopes (slope_plants), as before the map refresh of 10 Dec 2026
    --conform     nothing but the ground chunks' glbs as they lie in SourceArt/Redesign/Highcliff made watertight
                  (conform_ground: those not yet done); then STEPS=['meshes'], ONLY=['SM_Highcliff_Ground']
    --no-conform  a bake whose ground chunks are left a soup of quads, as before 10 Dec 2026
    --no-ground   only the layout, the scatter and the json (the ground chunks, facing and dressing glbs are kept)
    --quick       the plan, the walk and the layout only

Writes (Docs/UE59/HIGHCLIFF.md):
  SourceArt/highcliff.json                    the layout for the editor and the AI (buildings, markers, teams, rivers ...)
  SourceArt/highcliff_terrain.npz             heights, water, moisture, the paths
  SourceArt/Redesign/highcliff.json           the redesign level's list: chunks, props, lamps, smoke, trees, sun, sky
  SourceArt/Redesign/Highcliff/*.glb          the ground (49 chunks of 80 m, collision = its faces), the cliffs' facing,
                                              the baked stone (rubble, cut blocks, set stones; pebbles in 28 m chunks),
                                              the vines, the sea stacks, the blockers of decor taller than 15 cm
  SourceArt/Redesign/Highcliff/T_Highcliff_MaskA/B.png  the ground's layers at 25 cm (2240 x 2240)
  Saved/Highcliff/*.bin, index.json           the water and the scenery's quads (Tools/ue59/build_valley.py bakes them)
  Saved/Highcliff/scatter.json, .f32          every tree and plant (the level's AVLForest)
"""
import json
import math
import os
import sys
import time

import numpy as np
from scipy import ndimage as ndi
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import highcliff_plan as P  # noqa: E402
import rdkit as K  # noqa: E402
import rdassets as A  # noqa: E402
import hcassets as HA  # noqa: E402,F401   (registers Highcliff's props with rdassets.get)
import rddress as D  # noqa: E402
import lookmine_plan as LP  # noqa: E402
import glb_conform as GC  # noqa: E402
import walkways as WK  # noqa: E402
from rdkit import Mesh, rot_z, rot_x, rot_y  # noqa: E402
from rdassets import chipped, stone_tint  # noqa: E402
VP = P.VP
from valley_plan import Quads, write_quads, mesh_chunk, water_quads, seams, GRASS, DIRT, STONE, GRAVEL, MOSSY, COBBLE, SNOW, LEAVES, GRASS_SIDE, PATH, FARLEAF  # noqa: E402

N, CELL, HALF, CHUNK = P.N, P.CELL, P.HALF, P.CHUNK
X0 = Y0 = -HALF
MF = 2                                                    # the masks: 25 cm
SEED = 31
SUN_NOON = (230.0, 55.0)                                  # bearing (clockwise from north) and elevation of the level's midday sun
SUNV = (math.sin(math.radians(SUN_NOON[0])), math.cos(math.radians(SUN_NOON[0])), SUN_NOON[1])


def at(a, x, y):
    j = np.clip(((np.asarray(y) - Y0) / CELL).astype(int), 0, N - 1)
    i = np.clip(((np.asarray(x) - X0) / CELL).astype(int), 0, N - 1)
    return a[j, i]


def hz(G, x, y):
    return float(at(G["h"], np.float64(x), np.float64(y)))


# ------------------------------------------------------------------------------------------------ the ground's layers
def layers(G, F):
    """The ground material's weights at 25 cm (rddress.ground_layers, then what this map adds: beaches, banks, beds,
    the mines' yards, the keep's court)."""
    t0 = time.time()
    FM = {k: D.up(v, MF, 1 if v.dtype != bool else 0) for k, v in F.items()}
    up0 = lambda a: D.up(np.asarray(a, np.float64), MF, 0)
    up1 = lambda a: D.up(np.asarray(a, np.float64), MF, 1)
    MX, MY = D.grid_xy((N * MF, N * MF), CELL / MF, X0, Y0)
    track_d = up1(np.minimum(G["pathd"], 60.0))
    worn = np.zeros(G["h"].shape)
    yards = []
    for name, m in G["mines"].items():
        (ex, ey), (fx, fy) = P.mine_frame(m["pos"][0], m["pos"][1], m["yaw"])
        u = (G["X"] - m["pos"][0]) * ex + (G["Y"] - m["pos"][1]) * ey
        v = (G["X"] - m["pos"][0]) * fx + (G["Y"] - m["pos"][1]) * fy
        worn = np.maximum(worn, ((v < 0.5) & (v > -17.0) & (np.abs(u) < 10.5 + 0.3 * np.maximum(-v - 6, 0))) * 1.0)
        yards += [(m["pos"][0] - fx * 2.0, m["pos"][1] - fy * 2.0, 5.5), (m["pos"][0] - fx * 9.0 + ex * 5.0, m["pos"][1] - fy * 9.0 + ey * 5.0, 4.0)]
    a_, b_ = P.to_ab(G["X"], G["Y"])
    keep = (np.hypot((a_ + 4.0) / 12.0, b_ / 10.0) < 1.0) & (G["h"] > P.ROCK_Z - 0.5)
    worn = np.maximum(worn, keep * 0.75)
    for k in ("cottage", "fold"):
        cx, cy = P.PADS[k][:2]
        yards.append((cx, cy - 4.0, 4.0))
    for b in G["NET"]["bridges"].values():
        for e in (b["a"], b["b"]):
            yards.append((e[0], e[1], 3.0))
    L = D.ground_layers(FM, up0(worn), track_d, 1.5, CELL / MF, X0, Y0, SEED, yards)
    n2 = K.value_noise(MX, MY, 2.2, SEED + 5)
    n3 = K.value_noise(MX, MY, 9.0, SEED + 6)
    water = ~np.isnan(G["water"])
    dwater = up1(np.minimum(G["dwater"], 40.0))
    sea_d = up1(np.minimum(np.maximum(G["sds"], -10.0), 60.0))
    # beaches: pale sand (the path layer) with shingle (gravel) in bands and pale cobbles at the waterline
    beach = (1.0 - D.smooth(8.0, 16.0 + 6.0 * n3, sea_d)) * (sea_d > -0.5) * up0(G["h"] < 2.0)
    L["path"] = np.clip(np.maximum(L["path"], beach * (0.75 + 0.5 * n2)), 0, 1)
    L["gravel"] = np.clip(np.maximum(L["gravel"], beach * D.smooth(0.55, 0.75, n2) + (1.0 - D.smooth(0.0, 2.5, sea_d)) * 0.8), 0, 1)
    # river and lake banks: gravel and set stones by the water, moss where it is wet
    bank = (1.0 - D.smooth(0.4, 2.6, dwater)) * up0(~water)
    L["gravel"] = np.clip(np.maximum(L["gravel"], bank * (0.45 + 0.7 * n2)), 0, 1)
    L["cobble"] = np.clip(np.maximum(L["cobble"], (1.0 - D.smooth(0.0, 1.0, dwater)) * (0.35 + 0.8 * n2) * up0(~water)), 0, 1)
    L["moss"] = np.clip(np.maximum(L["moss"], (1.0 - D.smooth(1.0, 7.0, dwater)) * 0.5 * D.smooth(0.4, 0.7, n3) * (1.0 - L["path"])), 0, 1)
    # beds under water: gravel and earth
    wm = up0(water)
    L["gravel"] = np.where(wm > 0.5, np.clip(0.55 + 0.6 * (n2 - 0.5), 0, 1), L["gravel"])
    L["dirt"] = np.where(wm > 0.5, np.clip(0.4 + 0.8 * (n3 - 0.5), 0, 1), L["dirt"])
    L["path"] = np.where((wm > 0.5) & (sea_d < 0), np.clip(0.7 + 0.5 * (n3 - 0.5), 0, 1), L["path"])
    # the harbours (10 Dec 2026): a quay is set stone from wall to wall, no sand, shingle or moss on it (its ramp is a
    # packed road: the path layer, from the plan's pathd)
    qm = up0(G["quay"]) > 0.5
    for k in ("dirt", "path", "gravel", "moss"):
        L[k] = np.where(qm, 0.0, L[k])
    L["cobble"] = np.where(qm, 1.0, L["cobble"])
    # the grass's warmth (M_RD_Ground's lush mask, B.g: 0 a dry, sunlit, warm yellow-green, 1 a cool deep green): the
    # sun-facing slopes and the open tops and brinks warm and dry, the wet ground, the shade of the woods and of the
    # slopes turned from the sun cool and deep; broad patches and a fine grain so no field is one colour (second pass)
    sunf = up1(np.clip(G["sunf"], -1, 1))
    wet = up1(G["wet"])
    woods = up1(np.clip(G["treeb"] * 2.0, 0, 1))
    brink = up1(np.clip(P.smooth(G["drop3"], 0.3, 1.0) + 0.0, 0, 1))
    patch = K.value_noise(MX, MY, 38.0, SEED + 11) - 0.5
    L["lush"] = np.clip(0.5 + 0.55 * (wet - 0.45) - 0.9 * sunf + 0.45 * woods - 0.15 * brink + 0.5 * patch + 0.25 * (n2 - 0.5) + 0.25 * L["shade"], 0, 1)
    # the mountain walls' ledges: scree and moss, little grass
    wild = up1(G["wild"])
    L["gravel"] = np.clip(np.maximum(L["gravel"], wild * D.smooth(0.45, 0.65, n2) * 0.9), 0, 1)
    L["moss"] = np.clip(np.maximum(L["moss"], wild * D.smooth(0.5, 0.7, n3) * 0.7), 0, 1)
    print("layers: %.0f s" % (time.time() - t0))
    return L, FM


# ------------------------------------------------------------------------------------------------ the ground's mesh
def terrain(name, H, x0, y0, cell, lip, back, skirt=40.0, ghost=None):
    """lookmine_plan.terrain, but every upright face of the ground that no rock stands in front of (a step's riser, a
    bank) is the GROUND's own: M_RD_Ground draws it as the ground's side (a turf lip over soil with roots and stones
    under grass, a packed edge under a path, earth and stone strata deeper), on the face's own axis, lit as the face it
    is close by and as level ground from far off (Tools/redesign/build_look.py GROUND_CODE, FLAT_CODE). Its UV1 and UV2
    stay the face's own metres: the material reads the depth under the face's top edge from them.
    (8 Dec, first pass: risers of half a metre or less were moved into the ground with a normal straight up and the
    tops' mapping from above: every riser drew its column's texel smeared down the face, vertical streaks.)"""
    m = LP.terrain(name, H, x0, y0, cell, lip, back, skirt=skirt, ghost=ghost)
    sides = m.q.pop("ground_side", [])
    m.q.setdefault("ground", []).extend(sides)
    return m


CONFORM = True                                            # the ground's chunks are made watertight for Nanite (conform_ground)


def conform_ground(path):
    """A ground chunk's glb made watertight for Nanite (Tools/redesign/glb_conform.py, the map refresh of 10 Dec 2026;
    Docs/UE59/MAP_REFRESH.md, "the far slivers are HOLES"): the mesher's ground is a soup of quads whose edges nobody
    shares, Nanite's coarse levels tear it along the treads of every stepped slope, and from 500 m and more one looks
    through the ground at the fog: the pale slivers over Highcliff's slopes from the concept's view, white at the
    golden hour. Every T-junction gets a vertex; nothing moves, the collision's surface is what it was, the triangles
    are about 60 % more. ONCE only: a chunk that is no longer four vertices and six indices a quad is left as it is
    (-> None), so this can be asked for a folder that is partly done."""
    js, _ = GC.load(path)
    for prim in js["meshes"][0]["primitives"]:
        nv = js["accessors"][prim["attributes"]["POSITION"]]["count"]
        ni = js["accessors"][prim["indices"]]["count"] if "indices" in prim else -1
        if nv % 4 or ni != nv // 4 * 6:
            return None
    return GC.conform(path)


# ------------------------------------------------------------------------------------------------ the cliffs' facing
def rock_facing(runs, rng, shelter_at, skip=None, pale_at=None, big_at=None):
    """Natural rock over every run: columns 0.6 to 1.8 m wide, each standing out of the face by its own 4 to 45 cm, split
    into blocks taller than they are wide (0.8 to 2.4 m; on the mountain walls up to 4 m), each block a little off its
    column; the top block level with the ledge or a hand proud, now and then a step lower (a broken lip). Moss by
    shelter, at the foot and on the tops; pale stone by the sea."""
    m = Mesh("rock", seed=SEED + 50)
    count = 0
    for (start, along, n, L, lo, hi) in runs:
        R = np.stack([np.cross(-n, [0, 0, 1.0]), -n, [0, 0, 1.0]], axis=1)
        mid = start + along * L * 0.5
        big = bool(big_at(mid[0] + n[0] * 0.3, mid[1] + n[1] * 0.3)) if big_at else False
        pale = float(pale_at(mid[0] + n[0] * 0.3, mid[1] + n[1] * 0.3)) if pale_at else 0.0
        s = -0.2 - float(rng.uniform(0.0, 0.5))
        while s < L + 0.2:
            cw = float(rng.choice([0.625, 0.75, 0.875, 1.0, 1.25, 1.5] if not big else [1.0, 1.25, 1.5, 2.0, 2.5]))
            a0, a1 = max(s, -0.2), min(s + cw, L + 0.2)
            s += cw
            if a1 - a0 < 0.25:
                continue
            col_out = float(rng.choice([0.04, 0.08, 0.12, 0.18, 0.25, 0.32, 0.42], p=[0.1, 0.18, 0.2, 0.18, 0.15, 0.12, 0.07]))
            col_tint = stone_tint(rng, 0.88 + 0.12 * pale, 0.07, 0.035) * (1.0 + 0.12 * pale)
            z = lo - 0.08
            top_drop = 0.0 if rng.random() < 0.78 else float(rng.choice([0.25, 0.5, 0.75]))
            hi_c = hi - top_drop
            while z < hi_c - 1e-6:
                bh = float(rng.choice([0.75, 1.0, 1.25, 1.5, 1.75, 2.25] if not big else [1.5, 2.0, 2.5, 3.0, 4.0]))
                left = hi_c - z
                if left - bh < 0.55:
                    bh = left
                top = z + bh >= hi_c - 1e-6
                h = bh - 0.015
                if top and top_drop == 0.0:
                    h += float(rng.uniform(0.03, 0.12)) if rng.random() < 0.45 else -0.02
                out = col_out + float(rng.uniform(-0.05, 0.05))
                depth = 0.7
                c = start + along * (a0 + a1) * 0.5 + n * (out - depth * 0.5) + np.array([0, 0, z + h * 0.5])
                if skip is not None and skip(c):
                    z += bh
                    continue
                sh = shelter_at(c[0] + n[0] * 0.4, c[1] + n[1] * 0.4)
                foot = max(0.0, 1.0 - (z - lo) / 1.5)
                moss = float(np.clip(0.03 + 0.45 * sh + 0.35 * foot * rng.random() + (0.4 if top else 0.0) + rng.uniform(-0.25, 0.1) - 0.3 * pale, 0, 1))
                tint = col_tint * (1.0 + rng.uniform(-0.04, 0.04))
                chips = 0 if big else int(rng.choice([0, 0, 1, 1, 2]))
                chipped(m, c, (a1 - a0 - 0.02, depth, h), "stone", R=R, tint=tint, moss=moss, chips=chips, rng=rng, cell=0.25 if (a1 - a0) > 0.9 else 0.125, faces="front",
                        ground=1.0)
                count += 1
                z += bh
    return m, count


def facing_all(G, F):
    t0 = time.time()
    H = G["h"]
    water = ~np.isnan(G["water"])
    zone = ~water
    for b in G["NET"]["bridges"].values():
        zone &= b["d"] > 4.0
    runs = LP.wall_runs(H, X0, Y0, CELL, zone, drop=1.0)
    # (a face whose foot is in the water: the river's own bank, no rock facing; under water nothing)
    keep = []
    for r in runs:
        start, along, n, Lr, lo, hi = r
        p = start + along * Lr * 0.5 + n * 0.3
        if water[int(np.clip((p[1] - Y0) / CELL, 0, N - 1)), int(np.clip((p[0] - X0) / CELL, 0, N - 1))] and hi - lo < 2.5:
            continue
        keep.append(r)
    runs = keep
    near_mine = np.zeros(H.shape, bool)
    for name, mm in G["mines"].items():
        near_mine |= np.hypot(G["X"] - mm["pos"][0], G["Y"] - mm["pos"][1]) < 19.0
    cut_runs = [r for r in runs if near_mine[int(np.clip((r[0][1] + r[1][1] * r[3] * 0.5 - Y0) / CELL, 0, N - 1)), int(np.clip((r[0][0] + r[1][0] * r[3] * 0.5 - X0) / CELL, 0, N - 1))]]
    rock_runs = [r for r in runs if not any(r is c for c in cut_runs)]

    def shelter_at(x, y):
        j, i = int(np.clip((y - Y0) / CELL, 0, N - 1)), int(np.clip((x - X0) / CELL, 0, N - 1))
        return float(max(F["shelter"][j, i], 0.7 * F["shade"][j, i], 0.6 * G["wet"][j, i]))

    def skip(c):                                          # nothing over a mine's mouth or deep in its tunnel
        for mm in G["mines"].values():
            (ex, ey), (fx, fy) = P.mine_frame(mm["pos"][0], mm["pos"][1], mm["yaw"])
            u = (c[0] - mm["pos"][0]) * ex + (c[1] - mm["pos"][1]) * ey
            v = (c[0] - mm["pos"][0]) * fx + (c[1] - mm["pos"][1]) * fy
            if abs(u) < 2.0 and -0.8 < v < 7.0 and c[2] < mm["floor"] + 3.3:
                return True
        return False

    pale_at = lambda x, y: float(1.0 - P.smooth(at(G["sds"], x, y), 6.0, 30.0))
    big_at = lambda x, y: float(at(G["wild"], x, y)) > 0.5 and float(at(G["h"], x, y)) > 34.0
    rock, nr = rock_facing(rock_runs, np.random.default_rng(SEED + 1), shelter_at, skip, pale_at, big_at)
    cut, nc = LP.facing(cut_runs, np.random.default_rng(SEED + 2), shelter_at, skip)
    print("facing: %d runs (%d by the mines), %d rock blocks, %d cut blocks; %.0f s" % (len(runs), len(cut_runs), nr, nc, time.time() - t0))
    return [rock, cut], runs


def tunnel_roofs(G):
    """The rock over each mine's tunnel (dressing: a unit under it is on open ground to the grid) and timber lagging
    walls are the portal's own."""
    m = Mesh("roofs", seed=SEED + 60)
    for name, mm in G["mines"].items():
        (ex, ey), (fx, fy) = P.mine_frame(mm["pos"][0], mm["pos"][1], mm["yaw"])
        for k in range(13):
            v = 0.25 + k * 0.5
            x, y = mm["pos"][0] + fx * v, mm["pos"][1] + fy * v
            top = float(np.max([at(G["h"], x + ex * du, y + ey * du) for du in (-2.6, -2.3, 2.3, 2.6)]))
            top = max(top, mm["floor"] + 4.5)
            m.box((x, y, (mm["floor"] + 3.25 + top) * 0.5), (4.2, 0.52, top - mm["floor"] - 3.25), "quarry_back", R=rot_z(mm["yaw"]), top="ground", ground=1.0, edges=False)
    return m


# ------------------------------------------------------------------------------------------------ what grows and lies where
TREE_PITCH = 4.6


def jitter(pitch, seed):
    n = int(2 * HALF / pitch)
    i, j = np.meshgrid(np.arange(n), np.arange(n))
    x = X0 + (i + 0.12 + 0.76 * P.hash01(i, j, seed)) * pitch
    y = Y0 + (j + 0.12 + 0.76 * P.hash01(i, j, seed + 1)) * pitch
    return x.ravel(), y.ravel(), P.hash01(i, j, seed + 2).ravel(), P.hash01(i, j, seed + 3).ravel(), P.hash01(i, j, seed + 4).ravel()


def ecology(G, F):
    """Moisture from the landform and the water, the slopes' aspect, lobed groves, bush belts, conifers high and cold,
    broadleaf in the valleys; nothing where units build, work or walk."""
    X, Y, h = G["X"], G["Y"], G["h"]
    hs = P.gauss(h, 6.0)
    gy, gx = np.gradient(P.gauss(h, 4.0), CELL)
    slope = np.hypot(gx, gy)
    sunf = (-gx * SUNV[0] - gy * SUNV[1]) / np.sqrt(1.0 + gx * gx + gy * gy)
    Rm = 24.0
    ring_mean = np.zeros(X.shape)
    for rr in (Rm / 2.0, Rm):
        for k in range(8):
            a = 2 * math.pi * (k + 0.5 * (rr == Rm)) / 8
            ring_mean += ndi.shift(hs, (-rr * math.sin(a) / CELL, -rr * math.cos(a) / CELL), order=0, mode="nearest")
    moist_form = 0.5 + 0.5 * np.clip((ring_mean / 16.0 - hs) / (0.15 * Rm), -1.0, 1.0)
    wet = np.clip(0.55 * moist_form + 0.6 * (1.0 - P.smooth(G["dwater"], 3.0, 42.0)), 0.0, 1.0)
    G["wet"], G["sunf"], G["slope"] = wet, sunf, slope
    hmax = ndi.maximum_filter(h, 17)
    foot = P.smooth(hmax - h, 1.5, 4.0) * (~G["bed"])
    drop3 = ndi.maximum_filter(h, 3) - ndi.minimum_filter(h, 3)
    G["foot"], G["drop3"] = foot, drop3
    hard = np.maximum.reduce([(G["pads_w"] > 0.3) * 1.0, (G["pathd"] < P.PATH_WIDTH * 0.5 + 2.0) * 1.0, G["bed"] * 1.0, G["mine_mask"] * 1.0,
                              (G["dwater"] < 1.5) * 1.0, (G["sds"] < 14.0) * 1.0, G["kyard"] * 1.0])
    for b in G["NET"]["bridges"].values():
        hard = np.maximum(hard, (b["d"] < 10.0) * 1.0)
    for name, mm in G["mines"].items():
        hard = np.maximum(hard, (np.hypot(X - mm["pos"][0], Y - mm["pos"][1]) < 22.0) * 1.0)
    rock_top = G["isle"] & (h > P.ROCK_Z - 0.5)
    hard = np.maximum(hard, rock_top * 1.0)
    stand = (1.0 - P.smooth(slope, 0.5, 1.2)) * (1.0 - P.smooth(drop3, 0.5, 1.2))
    # groves: lobed clumps where the land suits them (wet hollows, the feet of cliffs, the water's banks, the high ledges)
    clump = np.zeros(X.shape)
    core = np.zeros(X.shape)
    pitch = 30.0
    n = int(2 * HALF / pitch)
    footb = P.gauss(foot, 10.0)
    bankband = P.smooth(G["dwater"], 3.0, 8.0) * (1.0 - P.smooth(G["dwater"], 14.0, 30.0))
    town_d = np.minimum(np.hypot(X - P.PADS["town0"][0], Y - P.PADS["town0"][1]), np.hypot(X - P.PADS["town1"][0], Y - P.PADS["town1"][1]))
    for i in range(n):
        for j in range(n):
            cx = X0 + (i + 0.15 + 0.7 * float(P.hash01(np.int64(i), np.int64(j), 501))) * pitch
            cy = Y0 + (j + 0.15 + 0.7 * float(P.hash01(np.int64(i), np.int64(j), 502))) * pitch
            c = (int((cy - Y0) / CELL), int((cx - X0) / CELL))
            if hard[c] > 0.5:
                continue
            isle_low = 0.35 * float(G["isle"][c] and G["rr"][c] > 1.3)       # (groves on Keep Rock's low ground break its ring)
            suit = 0.42 + 0.45 * wet[c] + 1.2 * footb[c] + 0.4 * bankband[c] + 0.5 * G["wild"][c] + isle_low - 1.0 * (1.0 - P.smooth(town_d[c], 60.0, 110.0))
            if float(P.hash01(np.int64(i), np.int64(j), 503)) > suit:
                continue
            R = 7.0 + 13.0 * float(P.hash01(np.int64(i), np.int64(j), 504)) ** 1.6
            j0, j1 = max(0, c[0] - int(1.6 * R / CELL)), min(N, c[0] + int(1.6 * R / CELL))
            i0, i1 = max(0, c[1] - int(1.6 * R / CELL)), min(N, c[1] + int(1.6 * R / CELL))
            dx, dy = X[j0:j1, i0:i1] - cx, Y[j0:j1, i0:i1] - cy
            u = np.hypot(dx, dy) / (R * P.lobe(np.arctan2(dy, dx), i * 131 + j, (0.22, 0.16, 0.10)))
            clump[j0:j1, i0:i1] = np.maximum(clump[j0:j1, i0:i1], 1.0 - P.smooth(u, 0.7, 1.0))
            core[j0:j1, i0:i1] = np.maximum(core[j0:j1, i0:i1], np.clip(1.0 - u, 0.0, 1.0))
    patch = P.smooth(VP.fbm(X, Y, 17.0, 505, 2), 0.5, 0.62)
    lines = np.maximum(0.7 * P.smooth(footb, 0.12, 0.3) * patch, 0.5 * bankband * P.smooth(VP.fbm(X, Y, 22.0, 506, 2), 0.5, 0.6))
    lines = lines * P.smooth(town_d, 60.0, 100.0)
    lone = (VP.noise(X, Y, 3.2, 151) > 0.952) * 0.6                          # (single trees on the open plateaus, as the concept's)
    # (the mountain walls' ledges: pines wherever a ledge is wide enough to stand on, the slope of the wall as a whole aside)
    ledge_ok = (1.0 - P.smooth(drop3, 0.4, 1.0)) * (1.0 - P.smooth(ndi.maximum_filter(drop3, 3), 0.8, 2.0) * 0.6)
    # (second pass: the forested hillside: pines climbing every ledge and grassy slope, thinning in a few clearings and
    # on the first rock band, none on the peaks)
    wildtrees = 0.95 * G["wild"] * P.smooth(VP.fbm(X, Y, 22.0, 507, 2), 0.28, 0.42) * ledge_ok * (h < 110.0)
    trees = np.clip(np.maximum(np.maximum.reduce([0.95 * clump, lines, lone]) * stand, wildtrees), 0, 1) * (hard < 0.5)
    treeb = P.gauss(trees, 6.0)
    depth = np.maximum(core, 0.0) * P.smooth(treeb, 0.35, 0.8)
    edge = P.smooth(treeb, 0.06, 0.22) * (1.0 - P.smooth(treeb, 0.4, 0.7))
    cold = np.clip(P.smooth(h, 24.0, 40.0) + 0.6 * G["wild"] + 0.5 * P.smooth(-sunf, 0.05, 0.3) * P.smooth(h, 14.0, 26.0), 0, 1)
    G.update(trees=trees, treeb=treeb, depth=depth, edge=edge, cold=cold, hard=hard)
    return trees


TREE_CLEAR = 1.0                                          # a tree's trunk and roots: metres clear of a prop's keep_out


def place_trees(G):
    """-> {mesh: (n, 5) x, y, z, yaw, scale}: the game's broadleaf trees (SM_Tree2_*) in the valleys and the redesign's
    pines (SM_RD_Pine_*) high and cold, many small and few large, the large ones in a grove's middle."""
    out = {}
    x, y, r1, r2, r3 = jitter(P.HALF * 0 + 4.6, 601)
    keep = r1 < at(G["trees"], x, y) * 0.9
    # (9 Dec, the detail audit: no tree in a prop. A tree stood in the rowboat drawn up on the west beach, two came up
    # through boulders, one stood at a signpost: the trees knew the towns, yards, roads and water, not the props set
    # down later. Its trunk and roots, a metre, clear of what a prop keeps clear, props()'s keep_out.)
    for (kx, ky, kr) in G.get("keep_out", []):
        keep &= np.hypot(x - kx, y - ky) > kr + TREE_CLEAR
    x, y, r2, r3 = x[keep], y[keep], r2[keep], r3[keep]
    dep = at(G["depth"], x, y)
    cold = at(G["cold"], x, y)
    z = at(G["h"], x, y) - 0.1

    def put(mesh, m, sc, yaw):
        a = np.stack([x[m], y[m], z[m], yaw, sc], axis=1).astype(np.float32)
        out[mesh] = np.concatenate([out[mesh], a]) if mesh in out else a

    pine = r3 * 0.999 < cold
    size = (r2 ** 2.2) * (0.3 + 0.7 * dep)
    yaw = (360.0 * r2 * 7.13) % 360.0
    for k, nm in enumerate("ABC"):
        m = pine & (np.where(size > 0.5, 2, np.where(size > 0.18, 0, 1)) == k)
        put("SM_RD_Pine_%s_Trunk" % nm, m, 0.8 + 0.4 * ((r2[m] * 31.0) % 1.0), yaw[m])
    kind = np.where(size > 0.55, np.where(r3 > 0.6, 0, 1), np.where(size > 0.2, 2, 3))
    for k, nm in enumerate("ABCD"):
        m = ~pine & (kind == k)
        lo, hi = ((0.75, 0.95), (0.75, 0.98), (0.8, 1.15), (0.8, 1.25))[k]
        put("SM_Tree2_%s_Trunk" % nm, m, lo + (hi - lo) * np.clip(0.35 * r3[m] + 0.65 * (0.4 + 0.6 * dep[m]), 0, 1), yaw[m])
    G["tree_xy"] = np.stack([x, y], axis=1)
    return out


SLOPES = True                                             # the slopes carry plants too (slope_plants; --no-slopes: as before 10 Dec)
RULES = dict(rubble_toe=0.9, pebble_toe=1.0, pebble_track=0.45, pebble_worn=0.1, cobble_track=1.0, cutblock_worn=0.01,
             grass=1.3, tallgrass=0.35, fern=0.14, bluebell=0.11, poppy=0.05, white=0.07, weed=0.3, bush=0.006, ledge_flowers=1.7, gap=0.4)
PLANTS = ("Grass", "TallGrass", "Fern", "Bluebell", "Poppy", "WhiteFlower", "Weed", "Bush")
# the slopes' grass (slope_plants): the most a column's neighbours may stand over or under it and it is still a slope
# (more is a face: rock stands in front of it); how far a slope's plant is sunk into its tread; its size beside a level
# ground's
SLOPE_MAX, SLOPE_SINK, SLOPE_SCALE = 0.8, 0.06, 0.85


def slope_plants(H, cell, x0, y0, F, L, mask_f, seed, rules=None, keep_out=(), tree_d=None, window=None, allow_soft=None):
    """Grass, ferns and flowers on the slopes (the map refresh, 10 Dec 2026; the owner: "grass covers the whole map").

    rddress.scatter puts nothing astride a step (its `flat`: a point's column and the eight round it at one height),
    so that no stone hangs over a riser. But a slope here IS steps: the banks laid back beside every road, the rivers'
    banks and the soft risers come down a quarter of a metre a column, and on all of that ground (30 % of Highcliff's
    grassy ground, 55,000 m2) there was one plant in 8 m2 against seven on level ground: every hillside was a bare
    green stair between meadows of grass. Measured from the bake's own scatter: 30,000 m2 of grassy ground had no
    plant within a 5 m square.

    This is the same scatter, with the same rules, on the stepped ground only: the heights are handed over flattened
    (so `flat` holds on a slope up to SLOPE_MAX a column and still fails on a face), nothing hard is asked for (no
    stones, no shrubs: nothing that blocks a cell, so the path grid is as it was), and each plant is then put on its
    OWN column's tread: drawn in towards the column's middle and a hand uphill, so its foot stands on one step and its
    uphill half is in the riser above, not in the air over the step below; a little smaller and a little deeper.
    -> [(kind, x, y, z, yaw, scale, tint)], as rddress.scatter's. Any map of these plans can call it
    (refresh_plan.py's dress() for the Lanternwick maps)."""
    ny, nx = H.shape
    stepped = ndi.maximum_filter(H, 3, mode="nearest") - ndi.minimum_filter(H, 3, mode="nearest")
    slope = (stepped >= 0.2) & (stepped <= SLOPE_MAX)
    if allow_soft is not None:
        slope &= allow_soft
    if not slope.any():
        return []
    things = D.scatter(H * (0.19 / SLOPE_MAX), cell, x0, y0, F, L, mask_f, seed, rules=rules, keep_out=keep_out, tree_d=tree_d, window=window,
                       allow=np.zeros(H.shape, bool), allow_soft=slope)
    gy, gx = np.gradient(ndi.gaussian_filter(H, 1.0, mode="nearest"), cell)
    out = []
    for (k, x, y, z, yaw, sc, tint) in things:
        if "Bush" in k or not any(p in k for p in PLANTS):
            continue
        j, i = min(max(int((x - x0) / cell), 0), nx - 1), min(max(int((y - y0) / cell), 0), ny - 1)
        cx, cy = x0 + (j + 0.5) * cell, y0 + (i + 0.5) * cell
        g = math.hypot(gx[i, j], gy[i, j]) or 1.0
        x2 = cx + 0.45 * (x - cx) + 0.14 * cell * gx[i, j] / g
        y2 = cy + 0.45 * (y - cy) + 0.14 * cell * gy[i, j] / g
        out.append((k, float(x2), float(y2), float(H[i, j]) - SLOPE_SINK, yaw, sc * SLOPE_SCALE, tint))
    return out


def dress(G, F, L):
    """rddress.scatter chunk by chunk; plants thin away from the paths, towns and water (a big map's overdraw)."""
    t0 = time.time()
    H = G["h"]
    allow = ~G["bed"] & (G["mine_mask"] == 0) & ~G["quay"] & ~G["ramp"]          # (a harbour's quay and ramp: paved)
    allow_soft = allow.copy()      # (grass, ferns and flowers: on the towns' building ground too; the owner, 10 Dec 2026)
    for k in ("town0", "town1"):
        cx, cy, hx, hy = P.PADS[k][:4]
        allow &= ~((np.abs(G["X"] - cx) < hx + 2) & (np.abs(G["Y"] - cy) < hy + 2))
    tree_d = np.full(H.shape, 99.0)
    if len(G["tree_xy"]):
        from scipy.spatial import cKDTree
        d, _ = cKDTree(G["tree_xy"]).query(np.stack([G["X"].ravel(), G["Y"].ravel()], axis=1), distance_upper_bound=20.0, workers=-1)
        tree_d = np.minimum(np.where(np.isfinite(d), d, 99.0).reshape(H.shape), 99.0)
    keep = list(G.get("keep_out", []))
    is_ledge = (G["drop3"] < 0.3) & (P.smooth(H - ndi.minimum_filter(H, 9), 1.2, 2.6) > 0.5)
    near = np.maximum.reduce([1.0 - P.smooth(G["pathd"], 6.0, 40.0), 1.0 - P.smooth(G["dwater"], 4.0, 30.0), P.smooth(G["treeb"], 0.05, 0.3)])
    things = []
    for cj in range(N // CHUNK):
        for ci in range(N // CHUNK):
            win = (X0 + ci * CHUNK * CELL, Y0 + cj * CHUNK * CELL, X0 + (ci + 1) * CHUNK * CELL, Y0 + (cj + 1) * CHUNK * CELL)
            things += D.scatter(H, CELL, X0, Y0, F, L, MF, SEED + 100 + cj * 7 + ci, rules=RULES, keep_out=keep, is_ledge=is_ledge, tree_d=tree_d, window=win, allow=allow, allow_soft=allow_soft)
    # the slopes (10 Dec 2026, the map refresh): after everything else, so what the first pass puts, and how it is
    # thinned below, is to the plant what it was (the thinning's dice are thrown in this order)
    nslope = len(things)
    if SLOPES:
        for cj in range(N // CHUNK):
            for ci in range(N // CHUNK):
                win = (X0 + ci * CHUNK * CELL, Y0 + cj * CHUNK * CELL, X0 + (ci + 1) * CHUNK * CELL, Y0 + (cj + 1) * CHUNK * CELL)
                things += slope_plants(H, CELL, X0, Y0, F, L, MF, SEED + 300 + cj * 7 + ci, rules=RULES, keep_out=keep, tree_d=tree_d, window=win, allow_soft=allow_soft)
    nslope = len(things) - nslope
    print("  slopes: %d plants before thinning" % nslope)
    # thin the plants far from paths, water and woods (the stones stay: they are where the land puts them)
    rng = np.random.default_rng(SEED + 7)
    out = []
    Hmin = ndi.minimum_filter(H, 3)                        # (the lowest ground within half a metre)
    for t in things:
        k = t[0]
        if any(p in k for p in PLANTS):
            w = 0.35 + 0.65 * float(at(near, t[1], t[2]))
            if rng.random() > w:
                continue
        elif any(p in k for p in ("Rubble", "CutBlock", "SetStone", "Pebble")):
            # (a stone on a slab step's edge sat on the upper tread and hung over the lower: down to the lower, 2 cm in)
            lo = float(at(Hmin, t[1], t[2]))
            if t[3] - lo < 0.6:
                t = (t[0], t[1], t[2], min(t[3], lo - 0.02)) + tuple(t[4:])
        out.append(t)
    print("dress: %d things (%d before thinning); %.0f s" % (len(out), len(things), time.time() - t0))
    return out


def vines_and_lips(G, runs, rng):
    """Vines hanging over the tops of faces 1.4 m and more where grass tops them; tufts and flowers on the brinks are
    rddress's (ledge flowers)."""
    m = Mesh("vines", seed=SEED + 70)
    nv = 0
    for (start, along, n, Lr, lo, hi) in runs:
        if hi - lo < 1.4 or hi > 60.0:
            continue
        s = rng.uniform(0.3, 2.0)
        while s < Lr - 0.3:
            if rng.random() < 0.22:
                p = start + along * s + n * 0.36
                yaw = math.degrees(math.atan2(n[0], -n[1]))
                m.add(A.get("SM_RD_Vine_%s" % "AB"[int(rng.integers(0, 2))]), (p[0], p[1], hi + 0.06), yaw, float(rng.uniform(0.8, 1.5)) * min(2.0, 1.0 + (hi - lo) / 10.0),
                      tint=(0.92, 1.0, 0.92))
                nv += 1
            s += rng.uniform(1.2, 3.2)
    return m, nv


def sea_stacks(G, rng):
    """Rock stacks off the coast (columns of chipped stone with grass and gulls' ledges on top), inside and beyond the map."""
    m = Mesh("stacks", seed=SEED + 80)
    spots = [(-232.0, -232.0, 7.0, 16.0), (-262.0, -185.0, 4.5, 9.0), (-185.0, -262.0, 5.0, 11.0), (-300.0, -230.0, 6.0, 14.0), (-226.0, -305.0, 5.5, 12.0),
             (-248.0, -268.0, 3.5, 6.0), (-330.0, -300.0, 8.0, 20.0), (-205.0, -215.0, 3.0, 4.5)]
    for (cx, cy, rr, hh) in spots:
        k = 0
        z = -4.0
        while z < hh:
            ch = float(rng.choice([1.0, 1.5, 2.0, 2.5]))
            rad = rr * (1.0 - 0.35 * max(0.0, z) / hh) * rng.uniform(0.9, 1.05)
            nb = max(4, int(rad * 1.6))
            for b in range(nb):
                a = 2 * math.pi * (b + 0.5 * (k % 2)) / nb
                w = 2 * rad * math.sin(math.pi / nb) + 0.25
                c = (cx + math.cos(a) * rad * 0.8, cy + math.sin(a) * rad * 0.8, z + ch * 0.5)
                chipped(m, c, (w, rad * 0.55, ch - 0.02), "stone", R=rot_z(math.degrees(a) + 90.0), tint=stone_tint(rng, 1.02, 0.06) * 1.05,
                        moss=float(np.clip((0.5 if z + ch > hh - 0.6 else 0.0) + rng.uniform(-0.2, 0.2) + (0.4 if z < 1.0 else 0.0), 0, 1)), chips=1, rng=rng, cell=0.25, ground=1.0)
            z += ch
            k += 1
        m.box((cx, cy, z - 0.2), (rr * 1.15, rr * 1.15, 0.5), "stone", R=rot_z(rng.uniform(0, 90)), tint=(0.9, 0.95, 0.85), moss=1.0, ground=1.0)
    return m


# ------------------------------------------------------------------------------------------------ the props and the layout
def props(G):
    """The redesign's props: [(mesh, x, y, yaw, scale, tags, z or None)]."""
    out = []
    add = lambda mesh, x, y, yaw=0.0, sc=1.0, tags=(), z=None: out.append((mesh, float(x), float(y), float(yaw), float(sc), list(tags), z))
    for name, mm in G["mines"].items():
        (ex, ey), (fx, fy) = P.mine_frame(mm["pos"][0], mm["pos"][1], mm["yaw"])
        team = mm["team"]
        tags = ["Selectable", "Name:Gold Mine", "Team:%s" % team, "Mounded"]
        add("SM_RD_MinePortal", mm["pos"][0], mm["pos"][1], mm["yaw"], 1.0, tags, mm["floor"])
        W = lambda u, v: (mm["pos"][0] + ex * u - fx * v, mm["pos"][1] + ey * u - fy * v)      # (u across, v out of the hill into the yard)
        y0 = mm["yaw"]
        for (u, v) in ((-3.2, 2.0), (3.4, 2.2)):
            add("SM_RD_LanternPost", *W(u, v), y0 + (180.0 if u > 0 else 0.0), 0.9, (), mm["floor"])
        for k in range(4):                                     # the track out of the tunnel into the yard, a cart on it
            add("SM_RD_Rails", *W(0.0, -2.0 + 4.0 * k + 2.0), y0 + 90.0, 1.0, (), mm["floor"] - 0.06)
        add("SM_RD_Cart", *W(0.0, 9.0), y0 + 90.0, 1.0, (), mm["floor"])
        add("SM_RD_Spoil_A", *W(-8.5, 8.0), y0 + 20.0, 1.0, (), mm["floor"])
        add("SM_RD_Spoil_B", *W(7.8, 11.5), y0 - 35.0, 1.0, (), mm["floor"])
        add("SM_RD_Barrel", *W(-4.6, 3.0), 10.0, 1.0, (), mm["floor"])
        add("SM_RD_Barrel", *W(-5.3, 3.6), 40.0, 0.92, (), mm["floor"])
        add("SM_RD_Crate_B", *W(4.8, 3.4), y0 + 12.0, 1.0, (), mm["floor"])
        add("SM_RD_Crate_A", *W(5.6, 4.5), y0 - 20.0, 1.0, (), mm["floor"])
        add("SM_RD_Pickaxe", *W(-2.6, 0.45), y0, 1.0, (), mm["floor"])
        add("SM_RD_Shovel", *W(-2.2, 0.45), y0 + 5.0, 1.0, (), mm["floor"])
        add("SM_RD_Planks", *W(-6.0, 12.5), y0 + 75.0, 1.0, (), mm["floor"])
        if name in ("falls", "keep"):
            add("SM_RD_Pallet_C", *W(6.5, 8.0), y0 + 10.0, 1.0, (), mm["floor"])
            add("SM_RD_Pallet_A", *W(5.0, 14.0), y0 - 8.0, 1.0, (), mm["floor"])
        else:
            add("SM_RD_Shed", *W(-8.6, 13.5), y0 + 90.0, 1.0, (), mm["floor"])
            add("SM_RD_Crane", *W(7.0, 9.5), y0 - 70.0, 1.0, (), mm["floor"])
    for bname, b in G["NET"]["bridges"].items():
        (ax, ay), (bx, by) = b["a"], b["b"]
        yaw = math.degrees(math.atan2(by - ay, bx - ax))
        mesh = "SM_RD_FootBridge" if bname == "falls" else "SM_RD_ArchBridge"
        # (WK.LIFT over its landings: its set stones lie within a centimetre of the road's height, and a deck level with
        # the ground under its ends is drawn through it in patches)
        add(mesh, (ax + bx) / 2, (ay + by) / 2, yaw, 1.0, ["Selectable", "Name:Bridge", "Team:Neutral"], b["z"] + WK.LIFT)
        L = math.hypot(bx - ax, by - ay)
        ux, uy = (bx - ax) / L, (by - ay) / L
        for (ex_, ey_, sgn) in ((ax, ay, -1.0), (bx, by, 1.0)):
            px, py = ex_ + ux * sgn * 1.4 - uy * 3.0, ey_ + uy * sgn * 1.4 + ux * 3.0
            add("SM_RD_LanternPost", px, py, yaw + (90.0 if sgn > 0 else -90.0), 0.85, (), None)
    # the cottage on the west mesa; its garden fence; a woodpile, a cart
    cx, cy = P.PADS["cottage"][:2]
    add("SM_RD_Cottage", cx, cy + 2.0, 0.0, 1.0)
    G["smoke"] = [(cx + 3.92, cy + 2.0, None)]
    fence = [(cx - 7.0, cy - 5.0), (cx - 4.6, cy - 5.6), (cx - 2.2, cy - 6.0)]
    fence2 = [(cx + 2.4, cy - 6.0), (cx + 4.8, cy - 5.7), (cx + 7.2, cy - 5.0), (cx + 8.4, cy - 2.9)]
    for line in (fence, fence2):
        for (a, b) in zip(line[:-1], line[1:]):
            add("SM_RD_Fence_A", a[0], a[1], math.degrees(math.atan2(b[1] - a[1], b[0] - a[0])), math.hypot(b[0] - a[0], b[1] - a[1]) / 2.4)
        add("SM_RD_Fence_B", line[-1][0], line[-1][1], 0.0)
    add("SM_RD_Signpost", cx - 1.0, cy - 9.0, 200.0)
    # the old sheepfold on the south mesa
    fx_, fy_ = P.PADS["fold"][:2]
    add("SM_RD_Sheepfold", fx_, fy_, 45.0)
    # Keep Rock: the keep's ruins on top (its gate towards the path's arrival from the south-west)
    rx, ry = P.RUINS
    # (9 Dec, "the castle in the middle is floating": it stood at ROCK_Z over a top the roads' banks had taken down 0.4
    # to 1.4 m under its sides. The plan holds the keep's yard level now (highcliff_plan.KEEP_YARD); the ruin stands 4 cm
    # into it, and main() checks that the ground under it is level (ON_LEVEL))
    add("SM_RD_KeepRuin", rx, ry, 45.0, 1.0, (), P.ROCK_Z - 0.04)
    # the watchtower beyond the east side (scenery: on the wooded shelf under the mountains)
    out_tower = (301.0, 40.5)                                # (level ground of the shelf beyond the east side: at (300, 52) a ledge ran under it)
    add("SM_RD_WatchtowerRuin", *out_tower, 0.0, 1.15, ["Backdrop"], None)
    G["tower"] = out_tower
    # the beach: a rowboat drawn up, a few boulders
    add("SM_RD_Rowboat", -258.0, -103.0, 130.0, 1.0, (), None)
    add("SM_RD_Rowboat", -103.0, -258.0, 320.0, 1.0, (), None)
    # signposts where the roads part; lantern posts along the main roads
    for (x, y, yaw) in ((P.HUB0[0] - 3.0, P.HUB0[1] + 3.0, 30.0), (-62.0, 86.0, 120.0), (-74.0, 70.0, 200.0), (-128.0, -50.5, 80.0)):
        add("SM_RD_Signpost", x, y, yaw)
        add("SM_RD_Signpost", *P.mir((x, y)), 90.0 - yaw)
    k = 0
    for name in ("base_down_nw", "base_down_se", "lake_nw", "lake_se", "coast_nw", "coast_se"):
        px, py, pz = G["PL"][name]
        for a in range(int(24 / P.DS), len(px) - int(12 / P.DS), int(48 / P.DS)):
            tx, ty = px[min(a + 1, len(px) - 1)] - px[a], py[min(a + 1, len(px) - 1)] - py[a]
            Lh = math.hypot(tx, ty) or 1.0
            sgn = 1 if k % 2 else -1
            x, y = px[a] - ty / Lh * 2.6 * sgn, py[a] + tx / Lh * 2.6 * sgn
            if at(G["dwater"], x, y) > 2.0 and at(G["drop3"], x, y) < 0.3:
                add("SM_RD_LanternPost", x, y, math.degrees(math.atan2(ty, tx)) + (90.0 if sgn > 0 else -90.0), 0.85)
            k += 1
    # rock piles (the concept's scattered heaps): boulders on the open plateaus and under cliffs
    rng = np.random.default_rng(SEED + 9)
    piles = [(-150.0, 30.0), (-60.0, 140.0), (-200.0, 60.0), (40.0, 150.0), (-100.0, -40.0), (-250.0, 120.0), (110.0, 120.0), (-30.0, 200.0)]
    piles += [P.mir(p) for p in piles]
    for n_, (cx, cy) in enumerate(piles):
        if at(G["hard"], cx, cy) > 0.5 or at(G["drop3"], cx, cy) > 0.3:
            continue
        for k2 in range(int(rng.integers(2, 5))):
            a, d = rng.uniform(0, 2 * math.pi), rng.uniform(0.0, 3.0)
            x, y = cx + math.cos(a) * d, cy + math.sin(a) * d
            if at(G["drop3"], x, y) < 0.4:
                add("SM_RD_Boulder_%s" % "ABC"[int(rng.integers(0, 3))], x, y, rng.uniform(0, 360), rng.uniform(0.7, 1.15), (), hz(G, x, y) - 0.2)
    keep_out = []
    big = {"SM_RD_Shed": 4.0, "SM_RD_Crane": 3.0, "SM_RD_Cart": 1.6, "SM_RD_MinePortal": 3.0, "SM_RD_Planks": 1.8, "SM_RD_Cottage": 6.0, "SM_RD_KeepRuin": 11.0,
           "SM_RD_Sheepfold": 8.0, "SM_RD_ArchBridge": 9.0, "SM_RD_FootBridge": 8.5, "SM_RD_Boulder_A": 1.4, "SM_RD_Boulder_B": 1.8, "SM_RD_Boulder_C": 1.8,
           "SM_RD_Spoil_A": 2.4, "SM_RD_Spoil_B": 1.8, "SM_RD_Rowboat": 2.2, "SM_RD_Rails": 2.2}
    for (mesh, x, y, yaw, sc, tags, z) in out:
        keep_out.append((x, y, big.get(mesh, 0.9) * sc))
    G["keep_out"] = keep_out
    return out


def decks(G):
    """The bridges' decks as Tools/redesign/walkways.py takes them."""
    return [WK.deck(b["a"], b["b"], b["z"], "SM_RD_FootBridge" if k == "falls" else "SM_RD_ArchBridge") for k, b in G["NET"]["bridges"].items()]


def off_walkways(G):
    """-> (metres from each cell to the nearest walkway cell, where a small post may stand: beside every walkway, off the
    decks and the ground their ends open on, on level dry ground). walkways.py, rule 3."""
    off = WK.walk_d(G["walkway"], CELL)
    ok = (off >= WK.CLEAR) & (G["dwater"] > 2.0) & (G["drop3"] < 0.3) & (WK.deck_d(G["X"], G["Y"], decks(G), past=4.0) > 0.5)
    return off, ok


def seat(G, mesh, x, y, yaw, sc):
    """A prop's height on the ground: the LOWEST ground under its footprint (a 25 cm grid over its turned bounds), so no
    edge of it stands in the air over a slab step (8 Dec, second pass: lantern posts and signposts were set at the
    ground under their middle and hung over the step beside them), 2 cm into it; never more than 35 cm under the ground
    at its middle (a post by a bank keeps its height). -> (z, the largest gap left under its edge)."""
    lo, hi = A.get(mesh).bounds()
    lo, hi = lo * sc, hi * sc
    xs = np.arange(lo[0], hi[0] + 0.01, 0.25)
    ys = np.arange(lo[1], hi[1] + 0.01, 0.25)
    U, V = np.meshgrid(xs, ys)
    c, s_ = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    wx, wy = x + U * c - V * s_, y + U * s_ + V * c
    if abs(x) < HALF - 1.0 and abs(y) < HALF - 1.0:
        hh = at(G["h"], wx, wy)
        mid = hz(G, x, y)
    else:                                                  # (beyond the map: the scenery's own ground, as outer() makes it)
        hh = outer(wx, wy, G["NET"])[0]
        mid = float(outer(np.array([[x]]), np.array([[y]]), G["NET"])[0][0, 0])
    z = max(float(hh.min()), mid - 0.35) - 0.02
    return z, float(max(0.0, z - float(hh.min())))


def under(G, mesh, x, y, yaw, sc, of="h"):
    """The ground under a prop's footprint (a 25 cm grid over its turned bounds), inside the map: -> (lowest, highest).
    of="drop3": the steps of the ground there instead (the highest: 1 m or more is a face, where the rock facing stands)."""
    lo, hi = A.get(mesh).bounds()
    lo, hi = lo * sc, hi * sc
    U, V = np.meshgrid(np.arange(lo[0], hi[0] + 0.01, 0.25), np.arange(lo[1], hi[1] + 0.01, 0.25))
    c, s_ = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
    hh = at(G[of], x + U * c - V * s_, y + U * s_ + V * c)
    return float(hh.min()), float(hh.max())


# props placed at a height of their own (z given) that stand ON the ground with all of their footprint: the ground under
# them must be level with that height, or they hang in the air over it or are sunk in it (the keep's ruin did: 9 Dec)
ON_LEVEL = ("SM_RD_KeepRuin",)


def layout(G, plist):
    """The layout for the editor's old builder and the AI: the realm's buildings (castle, tower, farms ...), markers,
    teams, the camera, the rivers; the redesign's props travel in the redesign json."""
    inst, markers = [], []

    def add(mesh, x, y, yaw=0.0, z=None, group="props", scale=1.0, **kw):
        it = dict(mesh=mesh, pos=[round(x, 3), round(y, 3), round(hz(G, x, y) if z is None else z, 3)], yaw=round(yaw, 2), scale=scale, group=group)
        it.update(kw)
        inst.append(it)
        return it

    def both(mesh, x, y, yaw, z, group, team=None, **kw):
        a = dict(kw)
        b = dict(kw)
        if team is not None:
            a["team"], b["team"] = 0, 1
        add(mesh, x, y, yaw, z, group, **a)
        mx, my = P.mir((x, y))
        add(mesh, mx, my, 90.0 - yaw, z, group, **b)

    z0 = G["padz"]["town0"]
    c0 = P.CASTLE0
    both("SM_Castle", c0[0], c0[1], -45.0, z0, "buildings", team=True)
    both("SM_WatchTower", P.TOWER0[0], P.TOWER0[1], -45.0, z0, "buildings", team=True)
    both("SM_Farmstead_A", -205.0, 128.0, 0.0, z0, "buildings", team=True)
    both("SM_Farmstead_B", -138.0, 188.0, -90.0, z0, "buildings", team=True)
    both("SM_PlazaBanner", c0[0] + 18.0, c0[1] - 16.0, -45.0, z0, "village", team=True)
    for (mesh, x, y, yaw) in (("SM_Well", -156.0, 140.0, 15.0), ("SM_HayStack", -218.0, 150.0, 20.0), ("SM_HayBale", -214.0, 146.0, 70.0), ("SM_HayCart", -200.0, 112.0, 30.0)):
        both(mesh, x, y, yaw, z0, "village")
    wheat = (-196.0, 186.0, 9.0, 6.0)
    for (cx, cy, hx, hy) in (wheat, P.mir(wheat[:2]) + (wheat[3], wheat[2])):
        for wy in np.arange(cy - hy + 1.4, cy + hy - 1.2, 1.0):
            for wx in np.arange(cx - hx + 1.4, cx + hx - 1.2, 1.0):
                add("SM_Wheat", float(wx), float(wy), 0.0, z0, "plants")
        VP.fence_rect(add, cx - hx + 0.5, cy - hy + 0.5, cx + hx - 0.5, cy + hy - 0.5, z0)

    # the harbours (10 Dec 2026; Haven Sound's pieces): the T pier on the quay's edge (the side's Dock: where its ships are
    # bought and mended, UVLHarbours), the harbour house and a crane on the quay, and the side's troop ship across the
    # pier's head (SM_TroopShip tagged TroopShip:<team>: UVLFleet puts the ship there and hides this one)
    for pt in P.PORTS:
        tm = pt["team"]
        (dx, dy), dyaw = pt["dock"]
        add("SM_Dock", dx, dy, dyaw, P.DOCK_Z, "buildings", team=tm)
        for (mesh, x, y, yaw) in pt["things"]:
            add(mesh, x, y, yaw, P.DOCK_Z, "port", team=tm)
        add("SM_TroopShip", pt["ship"][0], pt["ship"][1], pt["ship"][2], P.SEA, "props", tags=["TroopShip:%d" % tm], cloth=tm)

    def mk(tag, x, y, yaw=0.0):
        markers.append(dict(tag=tag, pos=[round(x, 2), round(y, 2), round(hz(G, x, y), 2)], yaw=yaw))

    B = G["NET"]["bridges"]
    mid = lambda b: ((b["a"][0] + b["b"][0]) / 2, (b["a"][1] + b["b"][1]) / 2)
    s0 = (c0[0] + 18.0, c0[1] - 8.0)
    mk("TeamStart:0", *s0, -45.0)
    mk("Rally:0", c0[0] + 36.0, c0[1] - 30.0, -45.0)
    mk("TeamStart:1", *P.mir(s0), 135.0)
    mk("Rally:1", *P.mir((c0[0] + 36.0, c0[1] - 30.0)), 135.0)
    mk("Middle", *P.AB(-38.0, 0.0))
    mk("Bridge", *mid(B["west"]))
    mk("EastBridge", *mid(B["east"]))
    mk("NorthBridge", *mid(B["falls"]))
    mk("SouthBridge", *mid(B["south"]))
    mk("Island", *P.AB(10.0, 30.0))
    mk("Ruins", *P.AB(-20.0, 0.0))
    mk("Lake", 214.0, 204.0)
    mk("HarbourW", *P.PORTS[0]["middle"])
    mk("HarbourS", *P.PORTS[1]["middle"])
    for name, mm in G["mines"].items():
        (ex, ey), (fx, fy) = P.mine_frame(mm["pos"][0], mm["pos"][1], mm["yaw"])
        tag = dict(mine0="QuarryWest", mine1="QuarryEast", falls="FallsMine", keep="KeepMine")[name]
        mk(tag, mm["pos"][0] - fx * 9.0, mm["pos"][1] - fy * 9.0)
    for (x, y) in ((-170.0, 150.0), (150.0, -170.0), (0.0, 0.0), (-120.0, -60.0), (-60.0, -120.0), (90.0, 150.0), (150.0, 90.0)):
        markers.append(dict(tag="Landmass", pos=[x, y, round(hz(G, x, y), 2)], yaw=0.0))
    teams = {}
    for t, c, yaw, be in ((0, c0, -45.0, B["west"]["a"]), (1, P.mir(c0), 135.0, B["east"]["b"])):
        teams[str(t)] = dict(name="player" if t == 0 else "enemy", castle=dict(key="castle%d" % t, kind="Castle", mesh="SM_Castle", team=t, pos=[c[0], c[1], z0], yaw=yaw,
                             pos_ue=[c[0] * 100, -c[1] * 100, z0 * 100]),
                             bridge_end=dict(pos=[be[0], be[1], B["west"]["z"]], pos_ue=[be[0] * 100, -be[1] * 100, B["west"]["z"] * 100]))
    R = G["NET"]["R"]
    rivers = {nm: [[round(float(r["x"][i]), 2), round(float(r["y"][i]), 2), round(float(r["lvl"][i]), 3), round(float(r["wl"][i] + r["wr"][i]), 2)]
                   for i in range(0, len(r["x"]), int(4.0 / P.DS)) if abs(r["x"][i]) < HALF + 40 and abs(r["y"][i]) < HALF + 40] for nm, r in R.items()}
    cam = dict(pos=[-60.0, -520.0, 330.0], az=8.0, el=30.0, hfov=50.0, width=1672, height=941)
    a, e = math.radians(cam["az"]), math.radians(cam["el"])
    fwd = (-math.sin(a) * math.cos(e), math.cos(a) * math.cos(e), -math.sin(e))
    cam["target"] = [cam["pos"][i] + fwd[i] * 800.0 for i in range(3)]
    sky = dict(clouds=[], flocks=[[0.0, 0.0, 70.0, 60.0], [-170.0, 150.0, 80.0, 60.0], [150.0, -170.0, 80.0, 60.0], [170.0, 170.0, 90.0, 50.0], [-200.0, -200.0, 60.0, 70.0]],
               birds_per_flock=6)
    r = np.random.default_rng(SEED + 20)
    for k in range(34):
        an, d = r.uniform(0, 2 * math.pi), r.uniform(80.0, 1100.0)
        sky["clouds"].append([round(math.sin(an) * d, 1), round(math.cos(an) * d, 1), round(r.uniform(230.0, 380.0), 1), round(r.uniform(60.0, 160.0), 1),
                              round(r.uniform(40.0, 100.0), 1), round(r.uniform(14.0, 30.0), 1)])
    buildable = [dict(name=n, team=t, z=G["padz"][n], centre=list(P.PADS[n][:2]), radii=list(P.PADS[n][2:4]), kind="build") for t, n in ((0, "town0"), (1, "town1"))]
    buildable += [dict(name=n, team=None, z=G["padz"][n], centre=list(P.PADS[n][:2]), radii=list(P.PADS[n][2:4]), kind="flat") for n in P.PADS if n.startswith("flat_")]
    return dict(name="Highcliff Reach", map="/Game/Maps/L_Highcliff", camera=cam,
                terrain=dict(cell=CELL, half=HALF, chunk=CHUNK, zmin=float(G["h"].min()), top=float(G["h"].max()), surfaces=VP.SLOTS),
                spawn=dict(pos=[s0[0], s0[1], z0], yaw=-45.0),
                places=dict(plaza=[c0[0] + 18.0, c0[1] - 16.0], plaza1=list(P.mir((c0[0] + 18.0, c0[1] - 16.0))), glade=list(P.AB(-20.0, 0.0)), middle=list(P.AB(-38.0, 0.0)),
                            bridges={k: dict(a=list(b["a"]), b=list(b["b"]), z=b["z"]) for k, b in B.items()},
                            mines={k: dict(pos=list(m["pos"]), yaw=m["yaw"], floor=m["floor"], team=m["team"]) for k, m in G["mines"].items()},
                            ports=[dict(team=pt["team"], quay=list(pt["quay"]), basin=list(pt["basin"]), dock=list(pt["dock"][0]), yaw=pt["dock"][1], ship=list(pt["ship"]),
                                        ramp_head=list(pt["ramp"]["head"]), ramp_foot=list(pt["ramp"]["foot"])) for pt in P.PORTS]),
                teams=teams, markers=markers, rivers=rivers, stream=rivers["arm_w"],
                lake=dict(level=G["NET"]["lake"], centre=list(P.LAKE[:2]), radii=list(P.LAKE[2:]), plunge=list(P.PLUNGE)), falls=dict(lip=list(P.LIP), height=P.LIP[2] - G["NET"]["lake"]),
                buildable=buildable, sky=sky, trees=dict(clear=dict(A=3.6, B=3.4, C=2.2, D=1.3), margin=1.5), instances=inst)


# ------------------------------------------------------------------------------------------------ the scenery round the map
LEAF_SHADES = np.array([(0.29, 0.385, 0.38), (0.44, 0.556, 0.53), (0.57, 0.706, 0.665), (0.71, 0.856, 0.78)], np.float32)


def outer(X, Y, NET):
    """The land beyond the playable square: the same land (benched as the map is), the river's upper stream in its gorge, the sea."""
    b = P.base(X, Y)
    xa, ya = np.minimum(X, Y), np.maximum(X, Y)
    mnt = P.mountain(X, Y)
    wild = P.smooth(mnt, 2.0, 6.0)
    soft_w, pair_w = P.wild_steps(xa, ya, mnt)                     # (benched as the map's own slopes are)
    pair = 0.45 * P.smooth(VP.fbm(xa, ya, 80.0, 205, 2), 0.25, 0.45) * (1.0 - wild) + pair_w * wild
    # (the peaks above the slopes are laid back, not benched: benched, a steep flank came out as one sheer pale face of
    # 150 m with ledges a block wide, a wall in every low view; now they are rock and snow on the scenery's own blocks)
    h = P.terrace(b, np.maximum(soft_w * wild, 0.9 * P.smooth(b, 95.0, 150.0)), pair)
    RF = P.river_field(NET, X, Y, 120.0)
    D_, W, LV = RF["D"], RF["W"] + 0.5, RF["lvl"]
    h = np.where(D_ < 60.0, np.minimum(h, LV + 0.5 + np.maximum(D_ - W, 0.0) * 0.9), h)
    river = D_ < W
    h = np.where(river, LV - 1.5, h)
    sds = P.sea_sdf(X, Y)
    sea = sds < 0.0
    water = np.where(river, LV, np.nan)
    water = np.where(sea, P.SEA, water)
    h = np.where(sea, np.minimum(h, -2.0 + 0.05 * sds), h)
    return h, water, sds


def crowns(X, Y, h, cell, seed, where, spacing, crown_r, crown_h, lift, cone):
    """The woods beyond the map as the ground: a broadleaf crown is a dome of slabs, a conifer a cone (cone 0..1)."""
    rng = np.random.default_rng(seed)
    top = h.copy()
    leaf = np.zeros(h.shape, bool)
    ny, nx = h.shape
    r = int(math.ceil(crown_r * 1.5 / cell))
    oy, ox = np.mgrid[-r:r + 1, -r:r + 1]
    x0, y0 = X[0, 0], Y[0, 0]
    for cy in np.arange(Y.min(), Y.max(), spacing):
        for cx in np.arange(X.min(), X.max(), spacing):
            px, py = cx + rng.uniform(0, spacing), cy + rng.uniform(0, spacing)
            s = 0.7 + 0.8 * rng.uniform() ** 2.2
            i, j = int((px - x0) / cell), int((py - y0) / cell)
            if not (r <= i < nx - r and r <= j < ny - r) or not where[j, i]:
                continue
            c = cone[j, i] > 0.5
            rr = crown_r * s * (0.7 if c else 1.0)
            d = np.hypot(ox, oy) * cell / rr
            if c:
                dome = h[j, i] + lift * 0.6 * s + crown_h * 2.2 * s * np.clip(1.0 - d, 0.0, 1.0)
            else:
                dome = h[j, i] + lift * s + crown_h * s * np.clip(1.0 - d * d, 0.0, 1.0) ** 0.55
            sl = (slice(j - r, j + r + 1), slice(i - r, i + r + 1))
            m = (d < 1.0) & (dome > top[sl])
            top[sl] = np.where(m, dome, top[sl])
            leaf[sl] |= m
    return top, leaf


RING2 = 1200.0


def scenery(NET):
    """The ring (1 m blocks to 440 m, 2 m to RING2) and the far lands (16 m blocks to 3.6 km), the V1 snow range beyond.
    (RING2 was 900 m; 1200 since the peaks stand P.SHELF further out, 9 Dec 2026: the first peaks' near flanks stay in 2 m blocks.)"""
    t0 = time.time()
    out = []
    xs2 = -RING2 + 2.0 * (np.arange(int(RING2)) + 0.5)
    X2, Y2 = np.meshgrid(xs2, xs2)
    zone2 = (np.abs(X2) < 440.0) & (np.abs(Y2) < 440.0)
    for cell in (1.0, 2.0):
        half = 440.0 if cell == 1.0 else RING2
        n = int(2 * half / cell)
        xs = -half + cell * (np.arange(n) + 0.5)
        X, Y = np.meshgrid(xs, xs)
        h, water, sds = outer(X, Y, NET)
        mat = np.full(X.shape, GRASS, np.uint8)
        gy, gx = np.gradient(h, cell)
        steep = np.hypot(gx, gy)
        mat[steep > 1.2] = STONE
        mat[(h > 70.0) & (VP.noise(X, Y, 37.0, 971) > 0.45)] = STONE
        mat[(h > 118.0 + 40.0 * (VP.fbm(X, Y, 120.0, 972, 2) - 0.5)) & (steep < 1.8)] = SNOW         # (second pass: the snow line lower, the close peaks white-capped)
        mat[~np.isnan(water)] = GRAVEL
        mat[(sds > 0) & (sds < 10.0) & (h < 2.0)] = PATH
        inside = (np.abs(X) < HALF) & (np.abs(Y) < HALF)
        # (the shelf behind the mountains' foot is woodland nearly throughout, 9 Dec 2026: it is what stands at the map's
        # side now, and its open glades were flat bright lawns from the base; the slopes and the coast keep their glades)
        mnt = P.mountain(X, Y)
        shelf = P.smooth(mnt, 4.0, 8.0) * (1.0 - P.smooth(mnt, 30.0, 45.0))
        wood = np.isnan(water) & (sds > 14.0) & (steep < 0.9) & (h < 165.0) & (VP.fbm(X, Y, 90.0, 973, 3) > 0.42 - 0.3 * shelf) & ~inside
        cone = P.smooth(h, 28.0, 50.0) + 0.0
        if cell == 1.0:
            top, leaf = crowns(X, Y, h, cell, 7, wood, 5.0, 3.0, 4.2, 3.0, cone)
            hole = inside
        else:
            zone = zone2
            top, leaf = crowns(X, Y, h, cell, 8, wood & ~zone, 7.0, 4.6, 5.2, 3.2, cone)
            hole = zone
        mat[leaf] = LEAVES
        top = P.slabs(top, cell)
        rise = (top - h) / 8.0
        tint = np.clip(4.0 * np.clip(rise - 0.3, 0.0, 1.0) / 0.7 + 1.4 * (VP.noise(X, Y, 7.0, 262) - 0.5), 0, 3.999).astype(np.uint8)
        tint = np.where(leaf, tint, np.clip(1.6 + 1.6 * (-gx * P.SUN[0] - gy * P.SUN[1]) + 1.2 * (VP.fbm(X, Y, 30.0, 52, 3) - 0.5), 0, 3.999).astype(np.uint8))
        wat = np.where(~inside, water, np.nan)
        out.append(dict(xs=xs, X=X, Y=Y, h=top, mat=mat, tint=tint, water=wat, hole=hole, cell=cell, shade_all=True))
        print("  ring %.0f m: %.0f s" % (cell, time.time() - t0))
    cell = 16.0
    xs = -3600.0 + cell * (np.arange(450) + 0.5)
    X, Y = np.meshgrid(xs, xs)
    h, water, sds = outer(X, Y, NET)
    gy, gx = np.gradient(h, cell)
    steep = np.hypot(gx, gy)
    mat = np.full(X.shape, FARLEAF, np.uint8)
    mat[(steep > 0.7) | (h > 120.0)] = STONE
    mat[(h > 135.0 + 50.0 * (VP.fbm(X, Y, 300.0, 974, 2) - 0.5)) & (steep < 1.8)] = SNOW
    mat[(sds > 0) & (sds < 30.0) & (h < 3.0)] = PATH
    mat[~np.isnan(water)] = GRAVEL
    inside = (np.abs(X) < RING2) & (np.abs(Y) < RING2)
    top = P.slabs(np.where(mat == FARLEAF, h + 6.0, h), cell)
    far = dict(xs=xs, X=X, Y=Y, h=top, mat=mat, tint=VP.relief(h, cell, 2.6), shade_all=True, water=np.where(inside, np.nan, water), hole=inside, cell=cell)
    print("scenery: %.0f s" % (time.time() - t0))
    return out, far


def write_quads_all(G, ring, far, rng_):
    """The water (the map's sheet, tagged Water; the sea and the stream beyond it) and the scenery's quads for the editor's baker."""
    os.makedirs(P.OUT, exist_ok=True)
    for p in os.listdir(P.OUT):
        if p.endswith(".bin"):
            os.remove(os.path.join(P.OUT, p))
    index = dict(ground=[], water=[], scenery=[])
    Gw = dict(xs=G["xs"], h=G["h"], water=G["water"], hole=None, cell=CELL)
    wq = Quads()
    for cj in range(N // CHUNK):
        for ci in range(N // CHUNK):
            q = water_quads(Gw, ci * CHUNK, (ci + 1) * CHUNK, cj * CHUNK, (cj + 1) * CHUNK)
            if q:
                for s, v in q.q.items():
                    wq.q.setdefault(0, []).extend(v)
    index["water"].append(dict(name="SM_%sWater" % P.NAME, quads=write_quads(os.path.join(P.OUT, "SM_%sWater.bin" % P.NAME), wq)))
    Gs = dict(xs=G["xs"], h=G["h"], mat=np.zeros(G["h"].shape, np.uint8), tint=np.zeros(G["h"].shape, np.uint8), skirt=40.0, hole=None, cell=CELL)
    if ring is not None:
        seams([Gs, ring[0], ring[1], far], [0.25, 0.25, 0.5, 2.0])
        if range_ is not None:
            pass
        shades = VP.SHADES
        total = 0
        for tag, S, step in (("Ring", ring[0], 440), ("RingB", ring[1], 450), ("Far", far, 225), ("Peaks", rng_, 250)):      # ("Peaks", not "Range": build_valley.py gives a Range V1's own materials)
            ny, nx = S["h"].shape
            for cj in range(0, ny, step):
                for ci in range(0, nx, step):
                    VP.SHADES = LEAF_SHADES if tag.startswith("Ring") else shades
                    try:
                        q = mesh_chunk(S, ci, min(nx, ci + step), cj, min(ny, cj + step), zfloor=None)
                    finally:
                        VP.SHADES = shades
                    if not q.q:
                        continue
                    name = "SM_%s%s_%d_%d" % (P.NAME, tag, ci // step, cj // step)
                    k = write_quads(os.path.join(P.OUT, name + ".bin"), q)
                    index["scenery"].append(dict(name=name, quads=k))
                    total += k
        q = Quads()
        for S2 in list(ring) + [far]:
            w = water_quads(dict(S2, hole=None), 0, S2["h"].shape[1], 0, S2["h"].shape[0])
            if w:
                for s, v in w.q.items():
                    q.q.setdefault(0, []).extend(v)
        # the open sea to the horizon (south-west), a sheet a little under the sea's level beyond the far lands
        E = 9000.0
        sea = [((-E, -E, -0.02), (-3600.0, -E, -0.02), (-3600.0, 1500.0, -0.02), (-E, 1500.0, -0.02)),
               ((-3600.0, -E, -0.02), (1500.0, -E, -0.02), (1500.0, -3600.0, -0.02), (-3600.0, -3600.0, -0.02))]
        for p in sea:
            q.q.setdefault(0, []).append((p, (0, 0, 1), tuple((a[0] / 4, a[1] / 4) for a in p), ((1, 1, 1),) * 4))
        index["water"].append(dict(name="SM_%sWaterFar" % P.NAME, quads=write_quads(os.path.join(P.OUT, "SM_%sWaterFar.bin" % P.NAME), q)))
        print("scenery quads: %d in %d meshes" % (total, len(index["scenery"])))
    json.dump(index, open(os.path.join(P.OUT, "index.json"), "w"), indent=1)
    return index


range_ = None


# ------------------------------------------------------------------------------------------------ the redesign's meshes
def bake_ground(G, L, F, things, facing, runs, meshes=True):
    """meshes False (--plants-only): the masks and the plants only; no mesh is written or taken away."""
    t0 = time.time()
    os.makedirs(P.RD_OUT, exist_ok=True)
    for p in os.listdir(P.RD_OUT):
        if meshes and p.endswith((".glb", ".json")) and p.startswith("SM_Highcliff_"):
            os.remove(os.path.join(P.RD_OUT, p))
    chunks = dict(ground=[], facing=[], scatter=[], pebbles=[], plants=[], backdrop=[], blockers=[])
    H = G["h"]
    # the decoration rules: blockers over 15 cm, cull groups, what is culled is in the ground
    TALL = ("Rubble", "CutBlock", "Bush")
    col = Mesh("SM_Highcliff_Decor_Col")
    cover = np.zeros(L["moss"].shape)
    res = CELL / MF
    for (k, x, y, z, yaw, sc, tint) in things:
        j, i = int((x - X0) / res), int((y - Y0) / res)
        if not (1 <= i < cover.shape[0] - 1 and 1 <= j < cover.shape[1] - 1):
            continue
        if "Pebble" in k:
            L["gravel"][i - 1:i + 2, j - 1:j + 2] = np.maximum(L["gravel"][i - 1:i + 2, j - 1:j + 2], 0.42)
        elif any(t in k for t in ("Fern", "Bluebell", "Poppy", "WhiteFlower")):
            cover[i - 1:i + 2, j - 1:j + 2] += 0.3
        if any(t in k for t in TALL):
            lo, hi = A.get(k).bounds()
            if hi[2] * sc > 0.15:
                w = max(0.3, min(hi[0] - lo[0], hi[1] - lo[1]) * sc * 0.85)
                col.box((x, y, z + 0.6), (w, w, 1.2), "col", R=rot_z(yaw), edges=False, ground=1.0)
    L["cover"] = np.clip(cover, 0, 1)
    to8 = lambda a: np.clip(np.round(a * 255.0), 0, 255).astype(np.uint8)
    Image.fromarray(np.dstack([to8(L[k]) for k in ("dirt", "path", "gravel", "cobble")])[::-1], "RGBA").save(os.path.join(P.RD_OUT, "T_Highcliff_MaskA.png"))
    Image.fromarray(np.dstack([to8(L["moss"]), to8(L["lush"]), to8(L["shade"]), to8(L["cover"])])[::-1], "RGBA").save(os.path.join(P.RD_OUT, "T_Highcliff_MaskB.png"))
    if not meshes:
        plants = [(k, x, y, z, yaw, sc) for (k, x, y, z, yaw, sc, tint) in things if any(p in k for p in PLANTS)]
        print("masks and %d plants; no mesh baked (--plants-only); %.0f s" % (len(plants), time.time() - t0))
        return json.load(open(os.path.join(K.OUT, "highcliff.json")))["chunks"], plants
    grass = np.clip(1.0 - np.maximum.reduce([L["dirt"], L["path"], L["gravel"] * 0.9, L["cobble"]]), 0, 1)[1::2, 1::2]
    lip = np.clip(grass * 1.2, 0, 1)
    # (a face is drawn dark and plain where facing stands in front of it; elsewhere it is the turf's earth side)
    back = np.zeros(H.shape, bool)
    for (start, along, n, Lr, lo, hi) in runs:
        k = np.arange(0.25, Lr, CELL)
        px = start[0] + along[0] * k - n[0] * 0.25
        py = start[1] + along[1] * k - n[1] * 0.25
        back[np.clip(((py - Y0) / CELL).astype(int), 0, N - 1), np.clip(((px - X0) / CELL).astype(int), 0, N - 1)] = True
    nq = 0
    # the ground's MESH under the bridges' decks (walkways.py, rule 2): nothing of it within 25 cm of a deck's top under
    # the deck; the record's heights are as they were
    Hm, ncut = WK.under_decks(H, G["X"], G["Y"], CELL, decks(G))
    jj, ii = np.nonzero(Hm != H)
    print("  under the decks: %d cells of the ground's mesh taken down, in %s" % (ncut, sorted(set("SM_Highcliff_Ground_%d_%d" % (i // CHUNK, j // CHUNK) for j, i in zip(jj, ii)))))
    for cj in range(N // CHUNK):
        for ci in range(N // CHUNK):
            a0, a1, b0, b1 = max(0, cj * CHUNK - 1), min(N, (cj + 1) * CHUNK + 1), max(0, ci * CHUNK - 1), min(N, (ci + 1) * CHUNK + 1)
            ghost = np.ones((a1 - a0, b1 - b0), bool)
            ghost[cj * CHUNK - a0:(cj + 1) * CHUNK - a0, ci * CHUNK - b0:(ci + 1) * CHUNK - b0] = False
            gm = terrain("SM_Highcliff_Ground_%d_%d" % (ci, cj), Hm[a0:a1, b0:b1], X0 + b0 * CELL, Y0 + a0 * CELL, CELL, lip[a0:a1, b0:b1], back[a0:a1, b0:b1],
                         skirt=40.0, ghost=ghost)
            gm.export(P.RD_OUT, collision="complex")
            if CONFORM:
                conform_ground(os.path.join(P.RD_OUT, gm.name + ".glb"))
            chunks["ground"].append(gm.name)
            nq += gm.count()
    print("  ground chunks: %d quads%s, %.0f s" % (nq, ", conformed" if CONFORM else "", time.time() - t0))
    side = lambda g: 28.0 if g == "pebbles" else 80.0
    groups = {}
    for fm in facing:
        for slot, quads in fm.q.items():
            for qd in quads:
                c = qd[0].mean(axis=0)
                key = ("facing", int((c[1] - Y0) // 80.0), int((c[0] - X0) // 80.0))
                groups.setdefault(key, Mesh("SM_Highcliff_Facing_%d_%d" % key[1:])).q.setdefault(slot, []).append(qd)
    plants = []
    for (k, x, y, z, yaw, sc, tint) in things:
        if any(p in k for p in PLANTS):
            plants.append((k, x, y, z, yaw, sc))
            continue
        g = "pebbles" if "Pebble" in k else "scatter"
        key = (g, int((y - Y0) // side(g)), int((x - X0) // side(g)))
        groups.setdefault(key, Mesh("SM_Highcliff_%s_%d_%d" % ((g.capitalize(),) + key[1:]))).add(A.get(k), (x, y, z), yaw, sc, tint)
    vm, nv = vines_and_lips(G, runs, np.random.default_rng(SEED + 4))
    for slot, quads in vm.q.items():
        for qd in quads:
            c = qd[0].mean(axis=0)
            key = ("plants", int((c[1] - Y0) // 80.0), int((c[0] - X0) // 80.0))
            groups.setdefault(key, Mesh("SM_Highcliff_Vines_%d_%d" % key[1:])).q.setdefault(slot, []).append(qd)
    for key in sorted(groups):
        groups[key].export(P.RD_OUT)
        chunks[key[0]].append(groups[key].name)
        nq += groups[key].count()
    st = sea_stacks(G, np.random.default_rng(SEED + 8))
    st.name = "SM_Highcliff_Stacks"
    st.export(P.RD_OUT)
    chunks["backdrop"].append(st.name)
    tr = tunnel_roofs(G)
    tr.name = "SM_Highcliff_TunnelRoofs"
    tr.export(P.RD_OUT)
    chunks["facing"].append(tr.name)
    if col.count():
        col.export(P.RD_OUT)
        chunks["blockers"].append(col.name)
    print("baked: %d quads in %d meshes, %d vines, %d decor blockers; %.0f s" % (nq + st.count(), sum(len(v) for v in chunks.values()), nv, col.count() // 6, time.time() - t0))
    return chunks, plants


def path_texture():
    """T_HC_path: the redesign's pale path, warmer and darker (the concept's tan earth tracks; the pale one read white
    from the RTS cameras in the low sun)."""
    src = os.path.join(K.OUT, "Textures", "T_RD_path.png")
    a = np.asarray(Image.open(src).convert("RGB"), np.float32) * np.float32((0.84, 0.74, 0.58))
    Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGB").save(os.path.join(P.RD_OUT, "T_HC_path.png"))


def write_scatter(SC):
    os.makedirs(P.OUT, exist_ok=True)
    index, off = [], 0
    with open(os.path.join(P.OUT, "scatter.f32"), "wb") as f:
        for mesh in sorted(SC):
            a = SC[mesh]
            f.write(a.astype("<f4").tobytes())
            index.append(dict(mesh=mesh, count=int(len(a)), offset=off))
            off += int(len(a)) * 5
    json.dump(index, open(os.path.join(P.OUT, "scatter.json"), "w"), indent=1)


def main(argv):
    global SLOPES, CONFORM
    t0 = time.time()
    SLOPES = "--no-slopes" not in argv
    CONFORM = "--no-conform" not in argv
    if "--conform" in argv:
        done, left, tri = 0, 0, [0, 0]
        for name in sorted(os.listdir(P.RD_OUT)):
            if name.startswith("SM_Highcliff_Ground_") and name.endswith(".glb") and not name.endswith("_Col.glb"):
                r = conform_ground(os.path.join(P.RD_OUT, name))
                if r is None:
                    left += 1
                else:
                    done += 1
                    tri = [tri[0] + r["triangles"][0], tri[1] + r["triangles"][1]]
        print("conformed %d ground chunk(s), %d -> %d triangles; %d were done already; %.0f s" % (done, tri[0], tri[1], left, time.time() - t0))
        return 0
    G = P.playable()
    P.report(G)
    fail, pct = P.walk(G)
    if "--scenery-only" in argv:                             # (the ground, dressing and layout as they are: only the water and the scenery)
        ring, far = scenery(G["NET"])
        write_quads_all(G, ring, far, VP.range_())
        return 1 if fail else 0
    trees = ecology(G, None)
    if "--quick" in argv:
        return 1 if fail else 0
    F = D.analyse(G["h"], CELL, sun=SUNV)
    plist = props(G)
    SC = place_trees(G)
    L = None
    things = []
    if "--no-ground" not in argv:
        L, FM = layers(G, F)
        things = dress(G, F, L)
        only_plants = "--plants-only" in argv
        facing, runs = ([], []) if only_plants else facing_all(G, F)
        chunks, plants = bake_ground(G, L, F, things, facing, runs, meshes=not only_plants)
        for (k, x, y, z, yaw, sc) in plants:
            SC.setdefault(k, [])
        arr = {}
        for (k, x, y, z, yaw, sc) in plants:
            arr.setdefault(k, []).append((x, y, z, yaw, sc))
        for k, v in arr.items():
            SC[k] = np.array(v, np.float32)
        SC = {k: v for k, v in SC.items() if len(v)}
        write_scatter(SC)
    else:
        chunks = json.load(open(os.path.join(K.OUT, "highcliff.json")))["chunks"]
    lay = layout(G, plist)
    if "--plants-only" not in argv:                          # (the ground is as it was: its record and the path's texture are not written again)
        path_texture()
        json.dump(lay, open(os.path.join(P.SRC, "highcliff.json"), "w"), indent=1)
        np.savez_compressed(os.path.join(P.SRC, "highcliff_terrain.npz"), h=G["h"].astype(np.float32), water=G["water"].astype(np.float32),
                            wet=(G["wet"] * 255).astype(np.uint8), path=(G["walkway"]).astype(np.uint8))
    props_out = []
    hung = []
    off_way, post_ok = off_walkways(G)
    for (mesh, x, y, yaw, sc, tags, z) in plist:
        # (10 Dec 2026, "idk why u put two lights IN the pathway": a road is 4.5 m wide where it meets a bridge and turns
        # there, so a lantern post 3 m off the bridge's line stood on it at two of the eight ends. No small post stands on
        # a walkway: it goes to the nearest level spot beside it)
        if z is None and mesh in ("SM_RD_Signpost", "SM_RD_LanternPost") and abs(x) < HALF - 1.0 and abs(y) < HALF - 1.0 and at(off_way, x, y) < 0.2:
            spot = WK.beside(post_ok, x, y, X0, Y0, CELL)
            if spot:
                print("  %s at (%.1f, %.1f) stood on a walkway: moved %.1f m to (%.1f, %.1f)" % (mesh, x, y, math.hypot(spot[0] - x, spot[1] - y), spot[0], spot[1]))
                x, y = spot
        if z is None:
            z, gap_ = seat(G, mesh, x, y, yaw, sc)
            if gap_ > 0.02 and mesh in ("SM_RD_Signpost", "SM_RD_LanternPost"):        # (a small post by a bank: a step aside to level ground)
                best = (gap_, x, y, z)
                for rr in (0.75, 1.5, 2.25, 3.0, 3.75, 4.5):
                    for k in range(8):
                        nx_, ny_ = x + rr * math.cos(k * math.pi / 4), y + rr * math.sin(k * math.pi / 4)
                        z2, g2 = seat(G, mesh, nx_, ny_, yaw, sc)
                        # (9 Dec, the detail audit: not to the foot of a face either. The signpost of the south-east side's
                        # meadow road had stepped 4.5 m aside to level ground under a rock step of 1.75 m and stood in its
                        # facing, its boards in the rock)
                        if g2 < best[0] - 1e-3 and at(G["pathd"], nx_, ny_) > P.PATH_WIDTH * 0.5 + 0.4 and at(off_way, nx_, ny_) >= 0.2                                 and under(G, mesh, nx_, ny_, yaw, sc, "drop3")[1] < 1.0:
                            best = (g2, nx_, ny_, z2)
                    if best[0] <= 0.02:
                        break
                gap_, x, y, z = best
            if gap_ > 0.02:
                hung.append((mesh, round(x, 1), round(y, 1), round(gap_, 2)))
        elif mesh in ON_LEVEL:
            g0, g1 = under(G, mesh, x, y, yaw, sc)
            if z - g0 > 0.06 or g1 - z > 0.3:
                hung.append((mesh, round(x, 1), round(y, 1), round(z - g0, 2)))
                print("NOT LEVEL under %s at %.1f %.1f: it stands at %.2f, the ground under it is %.2f to %.2f" % (mesh, x, y, z, g0, g1))
        props_out.append(dict(mesh=mesh, pos=[round(x, 3), round(y, 3), round(z, 3)], yaw=round(yaw, 2), scale=round(sc, 3), tags=tags))
    print("props seated: %d; %d still over a drop of more than 2 cm somewhere under them%s" % (len(props_out), len(hung), (": %s" % hung[:12]) if hung else ""))
    smoke = [[s[0], s[1], round(hz(G, s[0], s[1] - 2.0) if s[2] is None else s[2], 3)] for s in G["smoke"]]
    tower = G["tower"]
    rd = dict(name="Highcliff", map="/Game/Maps/L_Highcliff", sun=dict(noon=list(SUN_NOON)), mask=dict(x0=X0, y0=Y0, size=2 * HALF), half=HALF, centre=[0.0, 0.0],
              chunks=chunks, props=props_out, smoke=smoke, sky=lay["sky"], counts={k: int(len(v)) for k, v in SC.items()},
              focus=dict(nw=[-120.0, 96.0, hz(G, -120.0, 96.0)], centre=[0.0, 0.0, hz(G, 0.0, 0.0)]))
    json.dump(rd, open(os.path.join(K.OUT, "highcliff.json"), "w"), indent=1)
    if "--no-scenery" not in argv:
        ring, far = scenery(G["NET"])
        global range_
        write_quads_all(G, ring, far, VP.range_())
    print("highcliff: %d trees and plants in %d kinds, %d props, %d instances, %d markers; %.0f s" % (sum(len(v) for v in SC.values()), len(SC), len(plist), len(lay["instances"]),
          len(lay["markers"]), time.time() - t0))
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
